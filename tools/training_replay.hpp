#pragma once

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

struct Replay {
    std::string id;
    fs::path inputs;
    std::vector<uint8_t> solo_state;
    uint64_t end = 0;
    std::string network_name;
    bool mikhail = false;
    bool christmas = false;
};

class Queue {
public:
    Queue(fs::path directory, std::optional<lock::Key> key, bool enabled, std::function<std::string()> token)
        : directory_(std::move(directory)), key_(key), enabled_(enabled), available_(key.has_value() && net::report::support_available()),
          token_(std::move(token)),
          worker_([this](std::stop_token stop) { run(stop); }) {}

    ~Queue() {
        worker_.request_stop();
        wake_.notify_all();
    }

    bool enabled() const { return enabled_ && available_; }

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
        std::lock_guard guard(mutex_);
        pending_.push_back(std::move(replay));
        wake_.notify_all();
    }

private:
    bool prepare(const Replay& replay) {
        auto state_path = replay.inputs;
        state_path.replace_extension(".state");
        const bool solo = replay.id.starts_with("solo-");
        auto state_bytes = solo ? net::compress(replay.solo_state) : std::vector<uint8_t>{};
        if (!solo) {
            const auto saved = report::detail::read_all(state_path);
            state_bytes.assign(saved.begin(), saved.end());
        }
        if (state_bytes.empty()) return false;
        const auto inputs = tools::report::detail::read_all(replay.inputs);
        uint64_t first = 0, last = 0;
        const auto complete = net_record::complete_size(inputs, &first, &last);
        if (complete != inputs.size() || last < replay.end || !complete || first >= last) return false;
        const auto packed = net::compress({reinterpret_cast<const uint8_t*>(inputs.data()), inputs.size()});
        if (packed.empty()) return false;
        const auto locked_state = lock::seal(state_bytes, *key_);
        const auto locked_inputs = lock::seal(packed, *key_);
        if (locked_state.empty() || locked_inputs.empty()) return false;
        const auto target = directory_ / (replay.id + ".zip");
        const auto temporary = directory_ / (replay.id + ".tmp");
        if (!report::detail::write_zip(temporary, {
            {"replay.state.locked", {locked_state.begin(), locked_state.end()}},
            {"replay.inputs.locked", {locked_inputs.begin(), locked_inputs.end()}},
            {"replay.txt", std::string("Version ") + net::kVersion + "\n"
                           + (solo ? "Solo\n" : "Network Play\n")
                           + (replay.mikhail ? "--mikhail\n" : "")
                           + (replay.christmas ? "--test-course\n" : "")},
        })) return false;
        if (!replay.network_name.empty()) {
            const auto file = directory_ / (replay.id + ".name");
            std::ofstream name(file, std::ios::binary | std::ios::trunc);
            name << lock::hex(reinterpret_cast<const uint8_t*>(replay.network_name.data()), replay.network_name.size());
            name.close();
            if (!name) return false;
        }
        fs::rename(temporary, target);
        if (solo) fs::remove(replay.inputs);
        return true;
    }

    bool upload(const fs::path& path, std::stop_token stop) {
        const auto total = fs::file_size(path);
        if (!total) return false;
        std::ifstream file(path, std::ios::binary);
        crypto_blake2b_ctx hash;
        crypto_blake2b_init(&hash, 64);
        std::array<char, 64 * 1024> buffer;
        while (file.read(buffer.data(), buffer.size()) || file.gcount()) {
            if (stop.stop_requested() || !enabled_) return false;
            crypto_blake2b_update(&hash, reinterpret_cast<const uint8_t*>(buffer.data()), file.gcount());
        }
        if (!file.eof()) return false;
        std::array<uint8_t, 64> digest{};
        crypto_blake2b_final(&hash, digest.data());
        const auto checksum = lock::hex(digest.data(), digest.size());
        const auto id = path.stem().string();
        if (stop.stop_requested() || !enabled_) return false;
        const auto progress = net::report::training_progress(id, checksum, total, stop, enabled_);
        if (!progress) return false;
        auto source = path;
        source.replace_extension(".name");
        const auto network = progress->identity ? report::detail::read_all(source) : std::string{};
        const auto token = progress->identity ? token_() : std::string{};
        for (uint64_t offset = progress->next; offset < total;) {
            if (stop.stop_requested() || !enabled_) return false;
            const auto count = std::min<uint64_t>(net::report::kSupportZipLimit, total - offset);
            std::string part(count, '\0');
            file.clear();
            file.seekg(offset);
            if (!file.read(part.data(), count)) return false;
            const auto receipt = net::report::send_training_part(id, checksum, total, offset, part,
                offset == 0 ? token : std::string{}, offset == 0 ? network : std::string{}, stop, enabled_);
            if (!receipt || receipt->next <= offset) return false;
            offset = receipt->next;
        }
        return true;
    }

    void run(std::stop_token stop) {
        for (;;) {
            std::deque<Replay> jobs;
            {
                std::unique_lock guard(mutex_);
                wake_.wait_for(guard, stop, std::chrono::seconds(15), [this] { return !pending_.empty(); });
                jobs.swap(pending_);
            }
            try {
                if (key_ && !jobs.empty()) fs::create_directories(directory_);
                for (const auto& job : jobs) {
                    if (!key_ || !prepare(job))
                        std::printf("training replay %s: could not prepare archive\n", job.id.c_str());
                }
                if (stop.stop_requested()) break;
                if (enabled() && fs::exists(directory_))
                    for (const auto& entry : fs::directory_iterator(directory_)) {
                        if (stop.stop_requested() || !enabled_) break;
                        if (entry.path().extension() == ".zip" && upload(entry.path(), stop)) {
                            auto source = entry.path();
                            source.replace_extension(".name");
                            fs::remove(entry.path());
                            fs::remove(source);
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
    std::atomic<bool> enabled_;
    const bool available_;
    std::function<std::string()> token_;
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::deque<Replay> pending_;
    std::jthread worker_;
};

} // namespace tools::training
