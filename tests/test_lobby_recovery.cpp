#include "net/lobby.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

using namespace std::chrono_literals;
using net::Json;

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const std::string mode = argv[2];
    net::LobbyClient client;
    client.connect("build-16", "Recovery", argv[1], mode == "direct" ? "direct" : "");
    const auto welcome = client.wait_for("welcome", 5000);
    if (!welcome || (*welcome)["t"].as_string() != "welcome") return 3;
    const auto until = std::chrono::steady_clock::now() + 45s;
    if (mode == "guest") {
        while (!client.failed() && std::chrono::steady_clock::now() < until) std::this_thread::sleep_for(10ms);
        std::this_thread::sleep_for(1500ms);
        std::puts("guest finished");
        return client.failed() ? 0 : 4;
    }
    Json host = Json::object();
    host.set("t", "host"); host.set("name", "Room"); host.set("session", "1234567890abcdef");
    host.set("seats", 4); host.set("port", 47000); host.set("public", mode != "private");
    Json addresses = Json::array(); addresses.push("127.0.0.1:47000"); host.set("candidates", addresses);
    client.send(host);
    const auto hosted = client.wait_for("hosted", 5000);
    if (mode == "unconfirmed") {
        std::this_thread::sleep_for(1500ms);
        return !hosted && client.failed() ? 0 : 11;
    }
    if (!hosted || (*hosted)["code"].as_string() != "ABCDEF") return 5;
    Json state = Json::object();
    state.set("t", "update"); state.set("taken", 3); state.set("started", true);
    state.set("stage", 1); state.set("area", 2); state.set("difficulty", 3);
    client.send(state);
    Json watchers = Json::object(); watchers.set("t", "update"); watchers.set("watchers", 1); client.send(watchers);
    std::puts("READY"); std::fflush(stdout);
    bool flooded = false;
    unsigned restored = 0;
    while (std::chrono::steady_clock::now() < until) {
        if (mode == "direct" && client.failed()) {
            std::this_thread::sleep_for(1500ms);
            return 0;
        }
        if (mode == "idle") {
            if (argc > 3 && std::chrono::steady_clock::now() >= until - 45s + std::chrono::seconds(std::atoi(argv[3])))
                return 0;
        }
#ifndef LOBBY_BASELINE
        if (client.recovering() && mode == "destroy") return 0;
        if (client.recovering() && !flooded && mode != "cancel") {
            for (int i = 0; i < 10000; ++i) {
                state.set("taken", 2); state.set("stage", 5); state.set("area", i == 9999 ? 7 : 6);
                client.send(state);
            }
            flooded = true;
        }
        if (client.recovering() && mode == "cancel") {
            const auto start = std::chrono::steady_clock::now();
            Json end = Json::object(); end.set("t", "unhost"); client.send(end);
            std::this_thread::sleep_for(1500ms);
            if (client.take_relisted_code() || std::chrono::steady_clock::now() - start > 2s) return 6;
            return 0;
        }
        if (const auto code = client.take_relisted_code()) {
            ++restored;
            std::printf("RESTORED %s\n", code->c_str()); std::fflush(stdout);
            if (restored == 1 && *code != "ABCDEF") return 7;
            if (restored == 2 && *code != "BCDEFG") return 8;
            if (restored == 1) {
                Json ack = Json::object(); ack.set("t", "fixture_ack"); client.send(ack);
            }
        }
#endif
        while (auto message = client.next()) {
            if ((*message)["t"].as_string() == "done") return mode == "idle" || restored == 2 ? 0 : 9;
        }
        std::this_thread::sleep_for(10ms);
    }
    return 10;
}
