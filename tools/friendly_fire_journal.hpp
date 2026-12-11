#pragma once

#include "friendly_fire.hpp"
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
    explicit DamageJournal(std::filesystem::path folder)
        : folder_(std::move(folder)), worker_([this](std::stop_token stop) { write_rows(stop); }) {}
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

    void append_match(const std::string& id, uint64_t room, MatchTime times) {
        auto row = net::Json::object();
        row.set("room", damage_room_hex(room));
        if (times.started) row.set("startedAt", static_cast<double>(times.started));
        if (times.ended) row.set("endedAt", static_cast<double>(times.ended));
        append(id, row, Destination::match);
    }

    void append(std::string id, const net::Json& row, Destination destination = Destination::pending_and_csv) {
        if (id.empty()) return;
        {
            std::lock_guard guard(lock_);
            queue_.push_back({std::move(id), row.dump(), destination});
        }
        cv_.notify_one();
    }

    struct Pending {
        std::filesystem::path path;
        net::Json body;
        std::unique_ptr<DamageFileLock> lock;
    };

    static std::vector<Pending> pending(const std::filesystem::path& folder, const std::string& account) {
        std::vector<Pending> result;
        if (account.empty()) return result;
        std::error_code ec;
        for (std::filesystem::directory_iterator it(folder, ec), end; it != end; it.increment(ec)) {
            if (ec) break;
            const auto& file = *it;
            if (!file.is_regular_file(ec)) continue;
            const auto name = file.path().filename().string();
            constexpr std::string_view suffix = ".pending.jsonl";
            if (name.size() != 32 + suffix.size() || !name.ends_with(suffix) ||
                name.substr(0, 32).find_first_not_of("0123456789abcdef") != std::string::npos) continue;

            const auto id = name.substr(0, 32);
            auto lock = std::make_unique<DamageFileLock>(folder / (id + ".lock"));
            if (!*lock) continue; // another window still owns or is syncing this journal
            std::ifstream in(file.path(), std::ios::binary);
            struct Event { int hp = 0; bool ko = false; std::string receipt; };
            std::map<std::pair<uint64_t, int>, Event> hits;
            std::string room, line;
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
                } else if ((*r)["type"].as_string() == "hit") {
                    const auto hp = (*r)["hp"].as_number();
                    if (hp > 0 && hp <= 65535)
                        hits.try_emplace(key, Event{static_cast<int>(hp), (*r)["ko"].as_bool(), receipt});
                }
            }
            std::map<std::string, FriendlyFireTotals> sums;
            for (const auto& [key, hit] : hits) {
                if (hit.receipt.empty()) continue;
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
            body.set("uploadId", name.substr(0, 32));
            body.set("opponents", std::move(opponents));
            result.push_back({file.path(), std::move(body), std::move(lock)});
        }
        std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.path < b.path; });
        return result;
    }

    static std::string sync(const Pending& entry, const std::string& token) {
        const auto result = net::voice_service::player_request("friendly-fire-sync", entry.body.dump(), token);
        if (!result.ok()) return result.error;
        const auto reply = net::Json::parse(result.social_json);
        if (!reply || !(*reply)["ok"].as_bool() ||
            (*reply)["uploadId"].as_string() != entry.body["uploadId"].as_string())
            return "The server did not acknowledge the saved match.";
        if ((entry.body["startedAt"].as_number() || entry.body["endedAt"].as_number()) && !(*reply)["timingSaved"].as_bool())
            return "The server needs an update before it can save match times. Your records are still on this device.";
        auto saved = entry.path.parent_path() / (entry.body["uploadId"].as_string() + ".synced.jsonl");
        std::error_code ec;
        std::filesystem::rename(entry.path, saved, ec);
        if (ec) return "The server received the match, but its local file could not be marked synced.";
        return {};
    }

private:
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
        for (;;) {
            std::deque<QueuedRow> batch;
            {
                std::unique_lock guard(lock_);
                cv_.wait(guard, stop, [&] { return !queue_.empty(); });
                batch.swap(queue_);
            }
            if (batch.empty()) return;
            std::error_code ec;
            std::filesystem::create_directories(folder_, ec);
            for (const auto& [id, row, destination] : batch) {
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
                else append_csv(id, row);
            }
        }
    }

    std::filesystem::path folder_;
    std::mutex lock_;
    std::condition_variable_any cv_;
    std::deque<QueuedRow> queue_;
    std::jthread worker_;
};

} // namespace tools
