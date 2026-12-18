#pragma once

#include <functional>

#include "friendly_fire.hpp"
#include "delivery_files.hpp"
#include "net/json.hpp"
#include "net/random_bytes.hpp"
#include "net/voice_service.hpp"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <memory>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif
#include <thread>
#include <tuple>

namespace tools {

inline std::string damage_room_hex(uint64_t room) {
    char text[17];
    std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(room));
    return text;
}

inline std::string damage_upload_id() {
    std::array<uint8_t, 16> random{};
    if (!net::random_bytes(random.data(), random.size())) return {};
    std::string id;
    for (const uint8_t b : random) {
        id += "0123456789abcdef"[b >> 4];
        id += "0123456789abcdef"[b & 15];
    }
    return id;
}

class DamageFileLock {
public:
    explicit DamageFileLock(const std::filesystem::path& path) {
#ifdef _WIN32
        if (_wsopen_s(&fd_, path.c_str(), _O_CREAT | _O_BINARY | _O_RDWR | _O_NOINHERIT,
                      _SH_DENYRW, _S_IREAD | _S_IWRITE) != 0) fd_ = -1;
#else
        fd_ = ::open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if (fd_ >= 0 && flock(fd_, LOCK_EX | LOCK_NB) != 0) {
            ::close(fd_);
            fd_ = -1;
        }
#endif
    }
    ~DamageFileLock() {
#ifdef _WIN32
        if (*this) _close(fd_);
#else
        if (*this) ::close(fd_);
#endif
    }
    DamageFileLock(const DamageFileLock&) = delete;
    DamageFileLock& operator=(const DamageFileLock&) = delete;
    explicit operator bool() const { return fd_ >= 0; }
private:
    int fd_ = -1;
};

class DamageJournal {
public:
    explicit DamageJournal(std::filesystem::path folder, std::function<bool()> idle = {},
                           std::function<std::pair<std::string, std::string>()> session = {})
        : folder_(std::move(folder)), idle_(std::move(idle)), session_(std::move(session)), worker_([this](std::stop_token stop) { write_rows(stop); }) {}
    ~DamageJournal() {
        worker_.request_stop();
        cv_.notify_all();
        worker_.join();
    }
    static bool has_records(const std::filesystem::path& folder) {
        std::error_code ec;
        for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
            if (it->path().filename().string().ends_with(".pending.jsonl")) return true;
        return false;
    }

    enum class Destination { pending_and_csv, csv, match };

    struct MatchTime {
        uint64_t started = 0, ended = 0; // Unix milliseconds, zero if unknown
    };

    static MatchTime match_time(const std::filesystem::path& csv, std::string_view room) {
        auto path = csv;
        std::ifstream file(path.replace_extension(".match.jsonl"));
        MatchTime result;
        for (std::string line; std::getline(file, line) && !file.eof();) {
            const auto row = net::Json::parse(line);
            if (!row || (*row)["room"].as_string() != room) continue;
            const auto timestamp = [&](const char* key) {
                const auto n = (*row)[key].as_number();
                return n > 0 && n <= 4102444800000.0 ? static_cast<uint64_t>(n) : 0;
            };
            const auto started = timestamp("startedAt"), ended = timestamp("endedAt");
            if (started) result.started = started;
            if (ended) result.ended = ended;
        }
        return result;
    }

    void append_match(const std::string& id, uint64_t room, MatchTime times, bool stage = false) {
        auto row = net::Json::object();
        row.set("room", damage_room_hex(room));
        if (times.started) row.set("startedAt", static_cast<double>(times.started));
        if (times.ended) row.set("endedAt", static_cast<double>(times.ended));
        append(id, row, Destination::match, stage);
    }

    void append(std::string id, const net::Json& row, Destination destination = Destination::pending_and_csv, bool stage = false) {
        if (id.empty()) return;
        {
            std::lock_guard guard(lock_);
            auto saved=row; saved.set("deliveryVersion",2);
            (stage ? staged_ : queue_).push_back({std::move(id),saved.dump(),destination});
        }
        cv_.notify_one();
    }

    void publish_match() {
        {
            std::lock_guard guard(lock_);
            while (!staged_.empty()) {
                queue_.push_back(std::move(staged_.front()));
                staged_.pop_front();
            }
        }
        cv_.notify_one();
    }

    void wait_for_finished(std::chrono::steady_clock::time_point deadline) {
        std::unique_lock guard(lock_);
        cv_.wait_until(guard, deadline, [&] { return queue_.empty() && !writing_; });
    }

    struct Pending {
        std::filesystem::path path;
        net::Json body;
        std::unique_ptr<DamageFileLock> lock;
        net::Json keys;
    };

    static std::vector<Pending> pending(const std::filesystem::path& folder, const std::string& account,
                                        const std::string& token = {}, const std::function<bool()>& idle = {}) {
        std::vector<Pending> result;
        if (account.empty()) return result;
        std::error_code ec;
        for (std::filesystem::directory_iterator it(folder, ec), end; it != end; it.increment(ec)) {
            if (ec || (idle && !idle())) break;
            const auto& file = *it;
            if (!file.is_regular_file(ec)) continue;
            const auto name = file.path().filename().string();
            constexpr std::string_view suffix = ".pending.jsonl";
            if (name.size() != 32 + suffix.size() || !name.ends_with(suffix) ||
                name.substr(0, 32).find_first_not_of("0123456789abcdef") != std::string::npos) continue;

            const auto id = name.substr(0, 32);
            auto lock = std::make_unique<DamageFileLock>(folder / (id + ".lock"));
            if (!*lock) continue; // another window still owns or is syncing this journal
            const auto batch_path=folder/(id+".batch.json"), ack_path=folder/(id+".acked.json");
            auto ack=net::Json::parse(delivery::read_all(ack_path));
            if (!ack) ack=net::Json::object();
            const auto saved=net::Json::parse(delivery::read_all(batch_path));
            if (saved) {
                // A batch is immutable across retries, including a lost response after server commit.
                const auto upload=(*saved)["body"]["uploadId"].as_string();
                if ((*saved)["account"].as_string()!=account) continue;
                if (!(*ack)["batch-"+upload].as_bool()) {
                    result.push_back({file.path(),(*saved)["body"],std::move(lock),(*saved)["keys"]});
                    continue;
                }
            } else if (std::filesystem::exists(batch_path)) continue; // corrupt work is retained for inspection
            std::ifstream in(file.path(), std::ios::binary);
            struct Event {
                int hp = 0;
                bool ko = false;
                std::string receipt, victim_ticket, attacker_ticket;
                int victim = -1, attacker = -1;
            };
            using Pair = std::tuple<int, int, std::string, std::string>;
            std::map<std::pair<uint64_t, int>, Event> hits;
            std::string room,line; bool legacy=false;
            while (std::getline(in, line)) {
                const auto r = net::Json::parse(line);
                if (!r || (*r)["account"].as_string() != account) continue;
                const auto& event_room = (*r)["room"].as_string();
                if (room.empty()) room = event_room;
                if (event_room != room) continue;
                const double frame = (*r)["frame"].as_number(-1), index = (*r)["index"].as_number(-1);
                if (!(frame >= 0 && frame <= 4294967295.0 && index >= 0 && index <= 65535)) continue;
                const auto key = std::pair{static_cast<uint64_t>(frame), static_cast<int>(index)};
                const auto& receipt = (*r)["receipt"].as_string();
                if ((*r)["type"].as_string() == "receipt") {
                    if (auto hit = hits.find(key); hit != hits.end()) hit->second.receipt = receipt;
                } else if ((*r)["type"].as_string() == "identity") {
                    if (auto hit = hits.find(key); hit != hits.end()) {
                        hit->second.victim_ticket = (*r)["victimTicket"].as_string();
                        hit->second.attacker_ticket = (*r)["attackerTicket"].as_string();
                    }
                } else if ((*r)["type"].as_string() == "hit") {
                    legacy |= (*r)["deliveryVersion"].as_number()!=2;
                    const auto hp = (*r)["hp"].as_number();
                    const double victim = (*r)["victimSeat"].as_number(), attacker = (*r)["attackerSeat"].as_number();
                    if (hp > 0 && hp <= 65535 && 0 <= victim && victim <= 4 && 0 <= attacker && attacker <= 4)
                        hits.try_emplace(key, Event{static_cast<int>(hp), (*r)["ko"].as_bool(), receipt,
                            (*r)["victimTicket"].as_string(), (*r)["attackerTicket"].as_string(),
                            static_cast<int>(victim) - 1, static_cast<int>(attacker) - 1});
                }
            }
            in.close();
            // Old clients might already have sent an unknown subset under the journal ID.
            // Without a verifiable batch receipt, preserve it rather than risk duplicate totals.
            if (legacy) continue;
            if (!token.empty()) {
                std::map<Pair, std::string> resolved;
                for (auto& [key, hit] : hits) {
                    if (idle && !idle()) break;
                    if (!hit.receipt.empty() || hit.victim < 0 || hit.attacker < 0 || hit.victim == hit.attacker ||
                        hit.victim_ticket.empty() || hit.attacker_ticket.empty()) continue;
                    auto [proof, first] = resolved.try_emplace({hit.victim, hit.attacker, hit.victim_ticket, hit.attacker_ticket});
                    if (first)
                        proof->second = resolve_receipt(room, hit.victim, hit.attacker, hit.victim_ticket, hit.attacker_ticket, token, idle);
                    if (proof->second.empty() || (idle && !idle())) continue;
                    auto receipt_row = net::Json::object();
                    receipt_row.set("type", "receipt");
                    receipt_row.set("account", account);
                    receipt_row.set("room", room);
                    receipt_row.set("frame", static_cast<double>(key.first));
                    receipt_row.set("index", key.second);
                    receipt_row.set("receipt", proof->second);
                    std::ofstream out(file.path(), std::ios::binary | std::ios::app);
                    out << receipt_row.dump() << '\n';
                    out.close();
                    if (out) hit.receipt = proof->second;
                }
            }
            if (idle && !idle()) break;
            auto keys=net::Json::array();
            std::map<std::string, FriendlyFireTotals> sums;
            for (const auto& [key, hit] : hits) {
                const auto event_key=account+":"+std::to_string(key.first)+":"+std::to_string(key.second);
                if (hit.receipt.empty() || (*ack)[event_key].as_bool()) continue;
                keys.push(event_key);
                auto& sum = sums[hit.receipt];
                ++sum.hits; sum.hp += hit.hp; sum.ko += hit.ko;
            }
            if (sums.empty()) continue;
            auto body = net::Json::object(), opponents = net::Json::array();
            for (const auto& [receipt, sum] : sums) {
                auto row = net::Json::object();
                row.set("receipt", receipt);
                row.set("hits", static_cast<double>(sum.hits));
                row.set("hp", static_cast<double>(sum.hp));
                row.set("ko", static_cast<double>(sum.ko));
                opponents.push(std::move(row));
            }
            const auto times = match_time(folder / (id + ".csv"), room);
            if (times.started) body.set("startedAt", static_cast<double>(times.started));
            if (times.ended) body.set("endedAt", static_cast<double>(times.ended));
            body.set("gameSession", room);
            const auto batch_id=damage_upload_id(); if (batch_id.empty()) continue;
            body.set("uploadId",batch_id);
            body.set("opponents", std::move(opponents));
            auto batch=net::Json::object(); batch.set("account",account); batch.set("body",body); batch.set("keys",keys);
            if (!delivery::copy_write(batch_path,batch.dump())) continue;
            result.push_back({file.path(),std::move(body),std::move(lock),std::move(keys)});
        }
        std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.path < b.path; });
        return result;
    }

    static std::string sync(const Pending& entry, const std::string& token, const std::function<bool()>& idle = {}) {
        const auto result = net::voice_service::player_request("friendly-fire-sync", entry.body.dump(), token, idle);
        if (!result.ok()) return result.error;
        const auto reply = net::Json::parse(result.social_json);
        if (!reply || !(*reply)["ok"].as_bool() ||
            (*reply)["uploadId"].as_string() != entry.body["uploadId"].as_string())
            return "The server did not acknowledge the saved match.";
        if ((entry.body["startedAt"].as_number() || entry.body["endedAt"].as_number()) && !(*reply)["timingSaved"].as_bool())
            return "The server needs an update before it can save match times. Your records are still on this device.";
        const auto journal=entry.path.filename().string().substr(0,32);
        const auto ack_path=entry.path.parent_path()/(journal+".acked.json");
        auto ack=net::Json::parse(delivery::read_all(ack_path));
        if (!ack) ack=net::Json::object();
        for (const auto& key:entry.keys.items()) ack->set(key.as_string(),true);
        ack->set("batch-"+entry.body["uploadId"].as_string(),true);
        if (!delivery::copy_write(ack_path,ack->dump()))
            return "The server received the batch, but its local confirmation could not be saved. Retry uses the same batch.";
        // Preserve unresolved events. Restore the old synced filename only after EVERY hit is acknowledged.
        std::ifstream journal_file(entry.path,std::ios::binary);
        bool all_acked=bool(journal_file), saw_hit=false;
        for (std::string line;std::getline(journal_file,line);) {
            const auto row=net::Json::parse(line);
            if (!row) { all_acked=false; continue; }
            if ((*row)["type"].as_string()!="hit") continue;
            saw_hit=true;
            const auto frame=(*row)["frame"].as_number(-1),index=(*row)["index"].as_number(-1);
            if (!(frame>=0 && frame<=4294967295.0 && index>=0 && index<=65535)) { all_acked=false; continue; }
            const auto key=(*row)["account"].as_string()+":"+
                std::to_string(static_cast<uint64_t>(frame))+":"+std::to_string(static_cast<int>(index));
            all_acked &= (*ack)[key].as_bool();
        }
        all_acked &= !journal_file.bad(); journal_file.close();
        if (all_acked && saw_hit) {
            std::error_code error;
            std::filesystem::rename(entry.path,entry.path.parent_path()/(journal+".synced.jsonl"),error);
        }
        return {};
    }

private:
    static std::string resolve_receipt(const std::string& room, int victim, int attacker,
                                       const std::string& victim_ticket, const std::string& attacker_ticket,
                                       const std::string& token, const std::function<bool()>& idle) {
        auto body = net::Json::object(), tickets = net::Json::array();
        for (const auto& [seat, value] : {std::pair{victim, &victim_ticket}, std::pair{attacker, &attacker_ticket}}) {
            auto ticket = net::Json::object();
            ticket.set("seat", seat);
            ticket.set("ticket", *value);
            tickets.push(std::move(ticket));
        }
        body.set("gameSession", room);
        body.set("viewerSeat", victim);
        body.set("played", true);
        body.set("friendlyFire", true);
        body.set("tickets", std::move(tickets));
        const auto response = net::voice_service::player_request("resolve", body.dump(), token, idle);
        if (response.ok()) {
            if (const auto json = net::Json::parse(response.social_json))
                for (const auto& proof : (*json)["friendlyFire"].items())
                    if (proof["seat"].as_number(-1) == attacker) return proof["receipt"].as_string();
        }
        return {};
    }

    struct QueuedRow {
        std::string id, json;
        Destination destination;
    };

    static std::string csv_text(const std::string& value) {
        std::string quoted = "\"";
        if (!value.empty() && std::string_view("=+-@").find(value.front()) != std::string_view::npos)
            quoted += '\'';
        for (char c : value) {
            if (c == '\n' || c == '\r') c = ' ';
            if (c == '"') quoted += '"';
            quoted += c;
        }
        return quoted + '"';
    }

    void append_csv(const std::string& id, const std::string& line) {
        const auto row = net::Json::parse(line);
        if (!row || (*row)["type"].as_string() != "hit") return;
        const auto path = folder_ / (id + ".csv");
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        std::ofstream file(path, std::ios::binary | std::ios::app);
        if (ec || size == 0)
            file << "room,frame,attacker_seat,victim_seat,damage_hp,ko,attacker_account,victim_account,attacker_game_name,victim_game_name,recorded_account,direction,event_index\n";
        file << (*row)["room"].as_string() << ',' << static_cast<uint64_t>((*row)["frame"].as_number()) << ','
             << static_cast<int>((*row)["attackerSeat"].as_number()) << ',' << static_cast<int>((*row)["victimSeat"].as_number()) << ','
             << static_cast<int>((*row)["hp"].as_number()) << ',' << (*row)["ko"].as_bool() << ','
             << csv_text((*row)["attackerAccount"].as_string()) << ',' << csv_text((*row)["victimAccount"].as_string()) << ','
             << csv_text((*row)["attackerName"].as_string()) << ',' << csv_text((*row)["victimName"].as_string()) << ','
             << csv_text((*row)["account"].as_string()) << ',' << ((*row)["direction"].as_string() == "dealt" ? "dealt" : "taken") << ','
             << static_cast<int>((*row)["index"].as_number()) << '\n';
    }

    void write_rows(std::stop_token stop) {
        std::map<std::string, std::unique_ptr<DamageFileLock>> locks;
        bool sync_due = false, check_saved = bool(session_);
        for (;;) {
            std::deque<QueuedRow> batch;
            {
                std::unique_lock guard(lock_);
                cv_.wait_for(guard, stop, std::chrono::milliseconds(250), [&] {
                    return (!idle_ || idle_()) && (!queue_.empty() || sync_due);
                });
                if (idle_ && !idle_() && !stop.stop_requested()) continue;
                batch.swap(queue_);
                writing_ = !batch.empty() || sync_due;
            }
            if (batch.empty() && stop.stop_requested()) return;
            if (check_saved && (!idle_ || idle_())) {
                const auto [name, token] = session_();
                if (!name.empty() && !token.empty()) {
                    check_saved = false;
                    sync_due |= has_records(folder_);
                }
            }
            if (batch.empty() && !sync_due) continue;
            std::error_code ec;
            std::filesystem::create_directories(folder_, ec);
            while (!batch.empty()) {
                if (idle_ && !idle_() && !stop.stop_requested()) {
                    std::lock_guard guard(lock_);
                    queue_.insert(queue_.begin(), std::make_move_iterator(batch.begin()), std::make_move_iterator(batch.end()));
                    break;
                }
                auto [id, row, destination] = std::move(batch.front());
                batch.pop_front();
                auto& lock = locks[id];
                if (!lock) lock = std::make_unique<DamageFileLock>(folder_ / (id + ".lock"));
                if (!*lock) {
                    std::fprintf(stderr, "spikeout: unable to lock friendly fire record\n");
                    lock.reset();
                    continue;
                }
                if (destination == Destination::csv) {
                    append_csv(id, row);
                    continue;
                }
                const auto suffix = destination == Destination::match ? ".match.jsonl" : ".pending.jsonl";
                std::ofstream out(folder_ / (id + suffix), std::ios::binary | std::ios::app);
                out << row << '\n';
                out.close();
                if (!out) std::fprintf(stderr, "spikeout: unable to append friendly fire record\n");
                else {
                    append_csv(id, row);
                    sync_due |= bool(session_) && destination == Destination::pending_and_csv;
                }
            }
            if (session_) locks.clear();
            if (sync_due && !stop.stop_requested() && (!idle_ || idle_())) {
                sync_due = false;
                const auto [name, token] = session_();
                const auto may_resolve = [&] {
                    return !stop.stop_requested() && (!idle_ || idle_()) && session_().second == token;
                };
                auto jobs = name.empty() || token.empty() ? std::vector<Pending>{} : pending(folder_, name, token, may_resolve);
                if (idle_ && !idle_()) sync_due = true;
                for (auto& job : jobs) {
                    if ((idle_ && !idle_()) || stop.stop_requested()) {
                        sync_due = true;
                        break;
                    }
                    if (session_().second != token) break;
                    if (!sync(job, token, idle_).empty()) {
                        sync_due = idle_ && !idle_();
                        break;
                    }
                }
            }
            {
                std::lock_guard guard(lock_);
                writing_ = false;
            }
            cv_.notify_all();
        }
    }

    std::filesystem::path folder_;
    std::function<bool()> idle_;
    std::function<std::pair<std::string, std::string>()> session_;
    std::mutex lock_;
    std::condition_variable_any cv_;
    bool writing_ = false;
    std::deque<QueuedRow> queue_, staged_;
    std::jthread worker_;
};

} // namespace tools
