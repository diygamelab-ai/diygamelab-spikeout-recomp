#pragma once

#include "net/lobby.hpp"
#include "net/update.hpp"

#include <cstdint>
#include <cstdio>
#include <span>
#include <string>

namespace tools {

inline constexpr const char* kListedRoomGone = "The selected room is no longer listed. Refresh and select it again.";

struct ListedRoom {
    std::string session;
    std::string legacy_code; // Original Arcade Link hosts advertise only their lobby code.

    bool matches(const net::Json& room) const {
        return session.empty() ? !legacy_code.empty() && room["session"].as_string().empty() &&
                                    room["code"].as_string() == legacy_code
                               : room["session"].as_string() == session;
    }
};

inline std::optional<std::string> resolve_listed_room(net::LobbyClient& lobby, const ListedRoom& room, std::string& error) {
    for (int from = 0;;) {
        net::Json request = net::Json::object();
        request.set("t", "list"), request.set("from", from);
        lobby.send(request);
        const auto reply = lobby.wait_for("games", 3000);
        if (!reply || (*reply)["t"].as_string() != "games") {
            error = "Couldn't refresh the online room list.";
            return std::nullopt;
        }
        const auto& games = (*reply)["games"].items();
        for (const auto& game : games) {
            const auto& code = game["code"].as_string();
            if (room.matches(game) && !code.empty()) return code;
        }
        from += static_cast<int>(games.size());
        if (games.empty() || from >= (*reply)["total"].as_number()) break;
    }
    error = kListedRoomGone;
    return std::nullopt;
}

inline std::optional<net::Json> ask_room_by_code(net::LobbyClient& lobby, const net::Json& request,
                                                const std::string& name, const char* kind,
                                                std::span<const uint64_t> profiles, unsigned& selected) {
    auto ask = [&] {
        lobby.send(request);
        return lobby.wait_for("joining", 10000);
    };
    auto answer = ask();
    for (unsigned i = 0; i < profiles.size(); ++i) {
        if (i == selected) continue;
        if (!answer || (*answer)["t"].as_string() != "error") break;
        const auto reason = (*answer)["why"].as_string();
        if (reason != "that game is on another version" && !reason.starts_with("that game is on version ")) break;

        char build[17];
        std::snprintf(build, sizeof build, "%016llx", static_cast<unsigned long long>(profiles[i]));
        auto hello = net::Json::object();
        hello.set("t", "hello");
        hello.set("build", build);
        hello.set("name", name);
        hello.set("version", net::kVersion);
        if (*kind) hello.set("kind", kind);
        lobby.send(hello);
        const auto welcome = lobby.wait_for("welcome", 10000);
        if (!welcome || (*welcome)["t"].as_string() != "welcome") return welcome;
        answer = ask();
        if (answer && (*answer)["t"].as_string() == "joining") {
            selected = i;
            break;
        }
    }
    return answer;
}

} // namespace tools
