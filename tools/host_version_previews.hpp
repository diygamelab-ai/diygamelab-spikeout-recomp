// Read-only DIY room previews. The lobby introduces the addresses as usual.
// Only the dedicated UDP version query follows. No game seat is requested.
#pragma once

#include "netplay.hpp"
#include "net/update.hpp"

#include <compare>
#include <map>

namespace tools {

class HostVersionPreviews {
public:
    struct Room {
        uint64_t build, session;
        std::string code;
        auto operator<=>(const Room&) const = default;
    };

    void cancel() {
        if (worker_.joinable() && !done_) worker_.request_stop();
    }

    void collect() {
        std::lock_guard lock(result_lock_);
        for (auto& [room, result] : results_) cache_.insert_or_assign(room, std::move(result));
        results_.clear();
    }

    std::string version(const Room& room) const {
        const auto it = cache_.find(room);
        return it != cache_.end() && it->second.until > Clock::now() ? it->second.version : std::string{};
    }

    void refresh(const std::vector<Room>& page, const std::string& name, const std::string& url) {
        const auto now = Clock::now();
        std::erase_if(cache_, [&](const auto& entry) { return entry.second.until <= now; });
        if (worker_.joinable()) {
            if (!done_) {
                if (std::none_of(active_.begin(), active_.end(), [&](const Room& room) {
                        return std::find(page.begin(), page.end(), room) != page.end();
                    })) cancel();
                return;
            }
            worker_.join();
        }
        if (page.empty() || now < next_batch_) return;

        active_.clear();
        for (const auto& room : page) {
            if (room.session == 0 || room.code.empty() || cache_.contains(room)) continue;
            if (std::find(active_.begin(), active_.end(), room) != active_.end()) continue;
            active_.push_back(room);
            if (active_.size() == 6) break;
        }
        if (active_.empty()) return;
        done_ = false;
        next_batch_ = now + std::chrono::seconds(8);
        worker_ = std::jthread([this, rooms = active_, name, url](std::stop_token stop) {
            fetch(rooms, name, url, stop);
            done_ = true;
        });
    }

private:
    using Clock = std::chrono::steady_clock;
    struct Result {
        std::string version;
        Clock::time_point until;
    };
    std::map<Room, Result> cache_; // menu thread
    std::vector<Room> active_;
    Clock::time_point next_batch_{};
    std::atomic<bool> done_{true};
    std::mutex result_lock_;
    std::map<Room, Result> results_;
    std::jthread worker_; // joins before result storage is destroyed

    static std::optional<net::Json> wait(net::LobbyClient& lobby, const char* type, std::stop_token stop) {
        const auto until = Clock::now() + std::chrono::seconds(4);
        while (!stop.stop_requested() && !lobby.failed() && Clock::now() < until) {
            if (auto answer = lobby.wait_for(type, 80)) return answer;
        }
        return std::nullopt;
    }

    void record(const Room& room, std::string version) {
        const auto ttl = version.empty() ? std::chrono::seconds(60) : std::chrono::seconds(30);
        std::lock_guard lock(result_lock_);
        results_.insert_or_assign(room, Result{std::move(version), Clock::now() + ttl});
    }

    void fetch(const std::vector<Room>& rooms, const std::string& name, const std::string& url, std::stop_token stop) {
        net::LobbyClient lobby;
        net::Session probe({}, rooms.front().build);
        if (!probe.listen()) return;
        auto build = rooms.front().build;
        lobby.connect(hex64(build), name, url);
        const auto welcome = wait(lobby, "welcome", stop);
        if (!welcome || (*welcome)["t"].as_string() != "welcome" || stop.stop_requested()) return;
        find_addresses(lobby, probe, (*welcome)["turn"].as_bool(), {});
        const auto candidates = probe.candidates();
        if (candidates.empty()) return;

        for (const Room& room : rooms) {
            if (stop.stop_requested()) return;
            if (room.build != build) {
                auto hello = net::Json::object();
                hello.set("t", "hello");
                hello.set("build", hex64(room.build));
                hello.set("name", name);
                hello.set("version", net::kVersion);
                lobby.send(hello);
                const auto updated = wait(lobby, "welcome", stop);
                if (!updated || (*updated)["t"].as_string() != "welcome") return;
                build = room.build;
            }

            // The lobby lets a prospective watcher reach a full room. The UDP query below
            // is its own message and never goes through Session::join or Session::watch.
            lobby_introduce(lobby, probe, room.code, true);
            const auto response = wait(lobby, "joining", stop);
            if (!response || stop.stop_requested()) return; // discard late replies with this socket
            if ((*response)["t"].as_string() != "joining") {
                record(room, {});
                continue;
            }
            if ((*response)["code"].as_string() != room.code ||
                (*response)["session"].as_string() != hex64(room.session)) continue;

            net::GameInfo info;
            info.session = room.session;
            info.build = room.build;
            info.candidates = parse_addresses((*response)["candidates"]);
            std::string version;
            if (probe.request_host_version(info)) {
                const auto until = Clock::now() + std::chrono::milliseconds(2400);
                while (!stop.stop_requested() && Clock::now() < until) {
                    if (auto answer = probe.poll_host_version()) {
                        version = std::move(*answer);
                        break;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(30));
                }
            }
            if (!stop.stop_requested()) record(room, std::move(version));
        }
    }
};

} // namespace tools
