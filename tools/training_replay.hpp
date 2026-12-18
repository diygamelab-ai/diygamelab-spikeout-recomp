#pragma once

#include "network_training.hpp"
#include "net/compress.hpp"
#include "net/report.hpp"
#include "net/update.hpp"
#include "net_record.hpp"
#include "player_report.hpp"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <functional>
#include <mutex>
#include <thread>

namespace tools::training {

namespace fs = std::filesystem;

using net_record::Inputs;
using net_record::HashTable;
using net_record::kMagic;
using net_record::kHashEvery;
using net_record::u8path;

class SoloWriter {
public:
    bool start(const std::filesystem::path& path, std::size_t boards, uint64_t first) {
        out_.open(path, std::ios::binary | std::ios::trunc);
        if (!out_) return false;
        const auto utf8 = path.u8string();
        path_.assign(utf8.begin(), utf8.end());
        boards_ = boards, next_ = first;
        out_.write(kMagic, sizeof kMagic);
        put32(2), put32(static_cast<uint32_t>(boards)), put64(first);
        return static_cast<bool>(out_);
    }
    bool start(const std::string& path, std::size_t boards, uint64_t first) {
        return start(u8path(path), boards, first);
    }
    bool open() const { return out_.is_open(); }
    uint64_t next() const { return next_; } // (the frame to write next)
    const std::string& path() const { return path_; }
    void frame(const std::vector<Inputs>& in, HashTable* hashes = nullptr) {
        for (std::size_t b = 0; b < boards_; ++b) {
            const Inputs i = b < in.size() ? in[b] : Inputs{};
            const uint8_t bytes[4] = {i.bank0, i.bank1, i.controls, i.controls2};
            out_.write(reinterpret_cast<const char*>(bytes), 4);
        }
        if (next_ % kHashEvery == 0) { // (the check before this one's: every board's in by now)
            const std::vector<uint64_t> row = hashes && next_ >= kHashEvery ? hashes->take(next_ - kHashEvery) : std::vector<uint64_t>{};
            for (std::size_t b = 0; b < boards_; ++b) put64(b < row.size() ? row[b] : 0);
        }
        ++next_;
        if (next_ % 60 == 0) out_.flush(); // (a crash loses a second at most)
    }
    bool finish() {
        if (!out_.is_open()) return false;
        out_.close();
        return static_cast<bool>(out_);
    }
    void close() { (void)finish(); }
    ~SoloWriter() { close(); }

private:
    void put32(uint32_t v) {
        for (int i = 0; i < 4; ++i) out_.put(static_cast<char>(v >> (8 * i)));
    }
    void put64(uint64_t v) {
        for (int i = 0; i < 8; ++i) out_.put(static_cast<char>(v >> (8 * i)));
    }
    std::ofstream out_;
    std::string path_;
    std::size_t boards_ = 0;
    uint64_t next_ = 0;
};

struct Replay {
    std::string id;
    fs::path inputs;
    std::vector<uint8_t> solo_state;
    uint64_t end = 0;
    std::string network_name;
    bool mikhail = false;
    bool christmas = false;
    std::string metadata;
    fs::path delivery_copy;
};

class Queue {
public:
    Queue(fs::path directory, std::optional<lock::Key> key, bool enabled, std::function<std::string()> token,
          bool single_enabled = true, std::function<bool()> idle = {}, bool defer_solo = false)
        : directory_(std::move(directory)), key_(key), enabled_(enabled), single_enabled_(single_enabled), available_(key.has_value() && net::report::support_available()),
          token_(std::move(token)), idle_(std::move(idle)), defer_solo_(defer_solo),
          startup_captures_(existing_captures(directory_)),
          worker_([this](std::stop_token stop) { run(stop); }) {}

    ~Queue() {
        finish();
    }

    void finish() {
        worker_.request_stop();
        wake_.notify_all();
        if (worker_.joinable()) worker_.join();
    }

    bool enabled() const { return single_enabled_ && available_; }
    void set_single_enabled(bool value) {
        single_enabled_ = value;
        wake_.notify_all();
    }
    std::array<unsigned, 3> network_counts() const {
        return {network_pending_.load(), network_held_.load(), network_sent_.load()};
    }

    void set_enabled(bool value) {
        enabled_ = value;
        wake_.notify_all();
    }

    fs::path solo_inputs(const std::string& id) const {
        std::error_code error;
        fs::create_directories(directory_, error);
        return directory_ / (id + ".inputs");
    }

    void enqueue(Replay replay) {
        // A completed solo game must survive a packing failure or the next process exit.
        if (!defer_solo_) persist_solo(replay);
        std::lock_guard guard(mutex_);
        pending_.push_back(std::move(replay));
        wake_.notify_all();
    }

private:
    static std::vector<fs::path> existing_captures(const fs::path& directory) {
        std::vector<fs::path> found;
        std::error_code error;
        const auto root = directory / "network-copies";
        if (fs::exists(root, error))
            for (const auto& entry : fs::directory_iterator(root, error))
                if (entry.is_directory()) found.push_back(entry.path());
        return found;
    }

    bool persist_solo(Replay& replay) {
        if (!replay.id.starts_with("solo-")) return true;
        if (!replay.delivery_copy.empty()) return true;
        try {
            const auto dir=directory_/"solo-pending"/replay.id;
            fs::create_directories(dir);
            auto packed=net::compress(replay.solo_state);
            const auto inputs=report::detail::read_all(replay.inputs);
            if (packed.empty() || inputs.empty() || !copy_write(dir/"replay.state",{packed.begin(),packed.end()}) ||
                !copy_write(dir/"replay.inputs",inputs)) return false;
            auto job=net::Json::object(); job.set("end",double(replay.end)); job.set("name",replay.network_name);
            job.set("mikhail",replay.mikhail); job.set("christmas",replay.christmas); job.set("metadata",replay.metadata);
            if (!copy_write(dir/"job.json",job.dump())) return false; // commit last
            fs::remove(replay.inputs);
            replay.inputs=dir/"replay.inputs"; replay.delivery_copy=dir;
            replay.solo_state.clear();
            return true;
        } catch (const std::exception&) { return false; }
    }
    void startup_solo() {
        const auto root=directory_/"solo-pending";
        if (!fs::exists(root)) return;
        for (const auto& entry:fs::directory_iterator(root)) {
            const auto job=net::Json::parse(report::detail::read_all(entry.path()/"job.json"));
            const auto id=entry.path().filename().string();
            if (!job || id.size()!=37 || !id.starts_with("solo-") || id.substr(5).find_first_not_of("0123456789abcdef")!=std::string::npos) continue;
            const auto end=(*job)["end"].as_number(-1);
            if (!(end>=0 && end<=9007199254740991.0) || double(static_cast<uint64_t>(end))!=end) continue;
            Replay replay; replay.id=id; replay.inputs=entry.path()/"replay.inputs"; replay.delivery_copy=entry.path();
            replay.end=static_cast<uint64_t>(end); replay.network_name=(*job)["name"].as_string();
            replay.mikhail=(*job)["mikhail"].as_bool(); replay.christmas=(*job)["christmas"].as_bool();
            replay.metadata=(*job)["metadata"].as_string(); retained_.push_back(std::move(replay));
        }
    }
    void startup_network() {
        std::error_code error;
        fs::create_directories(directory_,error); if (error) return;
        network_lock_.emplace(directory_/"network-upload.lock",error);
        if (error) { network_lock_.reset(); return; }
        startup_solo();
    }
    void prepare_network() {
        std::error_code error;
        while (!startup_captures_.empty() && (!idle_ || idle_())) {
            const auto path = startup_captures_.back();
            try { prepare_network_copy(path, error); }
            catch (const std::exception& e) {
                ++network_held_;
                std::printf("training capture retained: %s\n",e.what());
            }
            if (idle_ && !idle_()) break;
            startup_captures_.pop_back();
        }
    }

    void prepare_network_copy(const fs::path& path, std::error_code& error) {
        error.clear();
        InstanceLock active(path/"active.lock",error);
        if (error) { ++network_held_; return; }
        const auto generation=copy_generation(path);
        const auto policy=net::Json::parse(report::detail::read_all(path/"source.json"));
        const auto source=net::Json::parse(report::detail::read_all(generation/"source.json"));
        const auto range=net::Json::parse(report::detail::read_all(generation/"range.json"));
        // Consent on a completed generation stays recorded; current consent gates actual upload.
        const bool eligible=policy && !(*policy)["migration"].as_bool() &&
            ((*policy)["source"].as_string()=="original" || ((*policy)["source"].as_string()=="diy" &&
              (*policy)["seat"].as_number(-1)==(*policy)["host"].as_number(-2)));
        if (!eligible || !source || !(*source)["selected"].as_bool() || !range || !valid_copy(generation)) {
            ++network_held_; return;
        }
        Replay replay; replay.id=path.filename().string();
        if (fs::exists(directory_/(replay.id+".received")) && !fs::exists(directory_/(replay.id+".zip"))) {
            ++network_held_; return; // legacy orphan confirmation needs evidence; never delete on filename alone
        }
        replay.inputs=generation/"replay.inputs"; replay.network_name=(*source)["sender"].as_string();
        replay.mikhail=(*source)["mikhail"].as_bool(); replay.christmas=(*source)["christmas"].as_bool();
        replay.metadata=policy->dump()+"\n"+range->dump(); replay.delivery_copy=path;
        if (prepare(replay)) {
            if (startup_network_.emplace(replay.id, path).second) ++network_pending_;
        } else if (!idle_ || idle_()) ++network_held_;
    }

    bool prepare(const Replay& replay) {
        if (!key_) return false; // keep raw copies when this build has no DIY encryption key
        const auto existing = directory_ / (replay.id + ".zip");
        if (fs::exists(existing)) return true; // retain the exact encrypted bytes across retries
        auto state_path = replay.inputs;
        state_path.replace_extension(".state");
        const bool solo = replay.id.starts_with("solo-");
        auto state_bytes = solo && !replay.solo_state.empty() ? net::compress(replay.solo_state) : std::vector<uint8_t>{};
        if (state_bytes.empty()) {
            const auto saved = report::detail::read_all(state_path);
            state_bytes.assign(saved.begin(), saved.end());
        }
        if (state_bytes.empty()) return false;
        const auto unpacked=net::decompress(state_bytes);
        if (!unpacked) return false;
        const auto inputs = tools::report::detail::read_all(replay.inputs);
        uint64_t first = 0, last = 0;
        const auto complete = net_record::complete_size(inputs, &first, &last);
        if (complete != inputs.size() || last < replay.end || !complete || (solo ? first >= last : first > last)) return false;
        const auto initial_frame=solo ? state_frame(*unpacked) : network_frame(*unpacked,input_boards(inputs));
        if (!initial_frame || (solo ? *initial_frame+1!=first : *initial_frame!=first)) return false;
        if (idle_ && !idle_()) return false;
        const auto packed = net::compress({reinterpret_cast<const uint8_t*>(inputs.data()), inputs.size()});
        if (packed.empty()) return false;
        const auto locked_state = lock::seal(state_bytes, *key_);
        const auto locked_inputs = lock::seal(packed, *key_);
        if (locked_state.empty() || locked_inputs.empty()) return false;
        const auto target = directory_ / (replay.id + ".zip");
        const auto temporary = directory_ / (replay.id + ".tmp");
        std::vector<std::pair<std::string, std::string>> files{
            {"replay.state.locked", {locked_state.begin(), locked_state.end()}},
            {"replay.inputs.locked", {locked_inputs.begin(), locked_inputs.end()}},
            {"replay.txt", std::string("Version ") + net::kVersion + "\n"
                           + (solo ? "Solo\n" : "Network Play\n")
                           + (replay.mikhail ? "--mikhail\n" : "")
                           + (replay.christmas ? "--test-course\n" : "")
                           + replay.metadata},
        };
        if (!solo) {
            auto events = replay.inputs; events.replace_extension(".events");
            if (const auto bytes = report::detail::read_all(events); !bytes.empty()) {
                const auto locked = lock::seal({reinterpret_cast<const uint8_t*>(bytes.data()),
                                                reinterpret_cast<const uint8_t*>(bytes.data()) + bytes.size()}, *key_);
                if (locked.empty()) return false;
                files.emplace_back("replay.events.locked", std::string(locked.begin(), locked.end()));
            }
        }
        if (!report::detail::write_zip(temporary, files)) return false;
        if (!replay.network_name.empty()) {
            const auto file = directory_ / (replay.id + ".name");
            std::ofstream name(file, std::ios::binary | std::ios::trunc);
            name << lock::hex(reinterpret_cast<const uint8_t*>(replay.network_name.data()), replay.network_name.size());
            name.close();
            if (!name) return false;
        }
        fs::rename(temporary, target);
        // Raw completed solo jobs remain recoverable until a matching receipt is durable.
        return true;
    }

    bool upload(const fs::path& path, std::stop_token stop) {
        const auto& enabled = path.stem().string().starts_with("solo-") ? single_enabled_ : enabled_;
        const auto total = fs::file_size(path);
        if (!total) return false;
        std::ifstream file(path, std::ios::binary);
        crypto_blake2b_ctx hash;
        crypto_blake2b_init(&hash, 64);
        std::array<char, 64 * 1024> buffer;
        while (file.read(buffer.data(), buffer.size()) || file.gcount()) {
            if (stop.stop_requested() || !enabled || (idle_ && !idle_())) return false;
            crypto_blake2b_update(&hash, reinterpret_cast<const uint8_t*>(buffer.data()), file.gcount());
        }
        if (!file.eof()) return false;
        std::array<uint8_t, 64> digest{};
        crypto_blake2b_final(&hash, digest.data());
        const auto checksum = lock::hex(digest.data(), digest.size());
        const auto id = path.stem().string();
        if (stop.stop_requested() || !enabled || (idle_ && !idle_())) return false;
        const auto progress = net::report::training_progress(id, checksum, total, stop, enabled, idle_);
        if (!progress) return false;
        auto source = path;
        source.replace_extension(".name");
        const auto network = progress->identity ? report::detail::read_all(source) : std::string{};
        const auto token = progress->identity ? token_() : std::string{};
        // The deployed GET endpoint can report an already-used ID complete before comparing its digest.
        // POST offset zero validates this archive's digest/size even in that case. Never delete on GET alone.
        if (progress->complete) {
            const auto count = std::min<uint64_t>(net::report::kSupportZipLimit, total);
            std::string part(count, '\0'); file.clear(); file.seekg(0);
            if (!file.read(part.data(), count)) return false;
            const auto checked = net::report::send_training_part(id, checksum, total, 0, part, token, network, stop, enabled, idle_);
            if (!checked || !checked->complete || checked->next != total) return false;
        }
        bool confirmed = progress->complete;
        for (uint64_t offset = progress->next; offset < total;) {
            if (stop.stop_requested() || !enabled || (idle_ && !idle_())) return false;
            const auto count = std::min<uint64_t>(net::report::kSupportZipLimit, total - offset);
            std::string part(count, '\0');
            file.clear();
            file.seekg(offset);
            if (!file.read(part.data(), count)) return false;
            const auto receipt = net::report::send_training_part(id, checksum, total, offset, part,
                offset == 0 ? token : std::string{}, offset == 0 ? network : std::string{}, stop, enabled, idle_);
            if (!receipt || receipt->next != offset+count) return false;
            offset = receipt->next;
            confirmed = receipt->complete && offset == total;
        }
        if (!confirmed) return false;
        {
            auto received = path; received.replace_extension(".received");
            if (!copy_write(received, checksum + " " + std::to_string(total) + "\n")) return false;
        }
        return true;
    }

    void run(std::stop_token stop) {
        try { startup_network(); }
        catch (const std::exception& error) { std::printf("training startup retained: %s\n", error.what()); }
        bool first_pass = true;
        for (;;) {
            std::deque<Replay> jobs;
            {
                std::unique_lock guard(mutex_);
                if (!first_pass) wake_.wait_for(guard, stop, std::chrono::seconds(5), [this] { return !pending_.empty(); });
                first_pass = false;
                if (idle_ && !idle_()) {
                    if (stop.stop_requested()) break;
                    wake_.wait_for(guard, stop, std::chrono::milliseconds(250), [this] { return !idle_ || idle_(); });
                    continue;
                }
                jobs.swap(pending_);
                while (!retained_.empty()) { jobs.push_back(std::move(retained_.front())); retained_.pop_front(); }
            }
            try {
                if (!stop.stop_requested() && network_lock_ && enabled_) prepare_network();
                if (key_ && !jobs.empty()) fs::create_directories(directory_);
                for (auto& job : jobs) {
                    bool prepared=false;
                    try {
                        if (!idle_ || idle_()) {
                            const bool same_launch = defer_solo_ && job.delivery_copy.empty();
                            prepared=persist_solo(job) && (same_launch || (single_enabled_ && key_ && prepare(job)));
                        }
                    }
                    catch (const std::exception& error) { std::printf("training preparation retained: %s\n",error.what()); }
                    if (!prepared) {
                        std::printf("training replay %s: retained for preparation retry\n",job.id.c_str());
                        retained_.push_back(std::move(job));
                    }
                }
                if (stop.stop_requested()) break;
                if (network_lock_ && available_ && fs::exists(directory_))
                    for (const auto& entry : fs::directory_iterator(directory_)) {
                        if (stop.stop_requested() || (idle_ && !idle_())) break;
                        if (entry.path().extension() == ".zip" &&
                            (!entry.path().stem().string().starts_with("net-") || startup_network_.contains(entry.path().stem().string())) &&
                            upload(entry.path(), stop)) {
                            auto source = entry.path();
                            source.replace_extension(".name");
                            // Clear committed raw jobs first; an interruption leaves the same ZIP/ID for retry.
                            fs::remove_all(directory_/"solo-pending"/entry.path().stem());
                            fs::remove(source);
                            if (const auto found = startup_network_.find(entry.path().stem().string()); found != startup_network_.end()) {
                                fs::remove_all(found->second); startup_network_.erase(found); --network_pending_; ++network_sent_;
                            }
                            fs::remove(entry.path());
                            std::printf("training replay: delivery confirmed\n");
                        }
                    }
            } catch (const std::exception& error) {
                std::printf("training replay: %s\n", error.what());
                if (stop.stop_requested()) break;
            }
        }
    }

    fs::path directory_;
    std::optional<lock::Key> key_;
    std::atomic<bool> enabled_, single_enabled_;
    const bool available_;
    std::function<std::string()> token_;
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::deque<Replay> pending_, retained_;
    std::optional<tools::InstanceLock> network_lock_;
    std::atomic<unsigned> network_pending_{0}, network_held_{0}, network_sent_{0};
    std::function<bool()> idle_;
    bool defer_solo_;
    std::vector<fs::path> startup_captures_;
    std::map<std::string, fs::path> startup_network_;
    std::jthread worker_;
};

} // namespace tools::training
