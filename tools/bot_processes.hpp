#pragma once

#include "bot_teammate.hpp"
#include "net/session.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tools {

class BotProcesses {
public:
    static constexpr std::size_t kCount = 3;
    enum class State { closed, waiting, joining, seated, closing };
    struct Replacement {
        std::string previous_name;
        spikebot::Fighter fighter;
    };
    struct Bot {
        SDL_Process* process = nullptr;
        State state = State::closed;
        std::string name, output, reason;
        std::size_t seat = net::kMaxSeats;
        uint8_t replacement_seat = net::kMaxSeats;
        uint64_t replacement_token = 0;
        bool attempted = false, in_progress = false, seat_ready = false, mikhail_account = false;
        spikebot::Fighter fighter = spikebot::Fighter::spike;
        spikebot::Order order = spikebot::kDefaultOrder;
        int requested = spikebot::message(spikebot::kDefaultOrder), received = requested;
        std::chrono::steady_clock::time_point stop_by{};
    };

    BotProcesses() = default;
    BotProcesses(const BotProcesses&) = delete;
    BotProcesses& operator=(const BotProcesses&) = delete;
    ~BotProcesses() { shutdown(); }

    bool has_waiting() const { return has_state(State::waiting); }
    bool has_joining() const { return has_state(State::joining); }

    bool open(spikebot::Fighter fighter, bool in_progress,
              uint8_t replacement_seat = net::kMaxSeats, uint64_t replacement_token = 0) {
        if (fighter == spikebot::Fighter::mikhail && !mikhail_account_) return false;
        for (Bot& bot : bots_) {
            if (bot.state != State::closed) continue;
            bot = {};
            bot.state = State::waiting;
            bot.fighter = fighter;
            bot.in_progress = in_progress;
            bot.replacement_seat = replacement_seat;
            bot.replacement_token = replacement_token;
            char name[11];
            std::snprintf(name, sizeof(name), "BOT-%06X", SDL_rand_bits() & 0xFFFFFFu);
            bot.name = name;
            return true;
        }
        return false;
    }

    const std::array<Bot, kCount>& bots() const { return bots_; }
    const auto& replacements() const { return replacements_; }

    void release_failed_replacements(net::Session& session) {
        for (auto& bot : bots_)
            if (bot.state == State::closed && bot.replacement_token)
                session.cancel_bot_replacement(std::exchange(bot.replacement_token, 0));
    }

    static std::string status(const Bot& bot) {
        switch (bot.state) {
        case State::waiting: return "Waiting for room";
        case State::joining: return "Joining";
        case State::seated: return "Seated (P" + std::to_string(bot.seat + 1) + ")";
        case State::closing: return "Closing";
        case State::closed: return bot.reason.empty() ? "Closed" : "Closed. " + bot.reason;
        }
        return {};
    }

    void set_mikhail_account(bool allowed) {
        mikhail_account_ = allowed;
        for (Bot& bot : bots_) {
            if (bot.fighter != spikebot::Fighter::mikhail || bot.mikhail_account == allowed) continue;
            if (write(bot, allowed ? spikebot::kAccountOn : spikebot::kAccountOff)) bot.mikhail_account = allowed;
        }
    }

    void launch(const std::string& program, const std::string& rom, uint64_t session, std::size_t owner,
                const net::Address& lan, uint8_t seats, const std::string& code, const std::string& lobby, uint64_t rollback, bool in_progress,
                const std::vector<std::string>& extra_args = {}, bool arcade_link = false, bool mikhail_room = false) {
        for (Bot& bot : bots_) {
            if (bot.state != State::waiting || bot.in_progress != in_progress) continue;
            if (bot.fighter == spikebot::Fighter::mikhail && !mikhail_room) {
                stop(bot, "Mikhail needs a DIY Game Lab room with extra fighters");
                continue;
            }
            if (bot.fighter == spikebot::Fighter::mikhail && !mikhail_account_) {
                stop(bot, "Sign in under Player Account to use Mikhail");
                continue;
            }
            bot.attempted = true;
            char id[17];
            std::snprintf(id, sizeof(id), "%016llx", static_cast<unsigned long long>(session));
            std::vector<std::string> args{program, "--headless-teammate", rom, "--bot-teammate", bot.name,
                                          std::to_string(owner), id, "--bot-fighter", std::to_string(static_cast<int>(bot.fighter))};
            if (in_progress) args.push_back("--bot-in-progress");
            if (mikhail_room) args.push_back("--mikhail");
            if (bot.replacement_token)
                args.insert(args.end(), {"--bot-replacement", std::to_string(bot.replacement_seat), std::to_string(bot.replacement_token)});
            if (arcade_link) {
                args.insert(args.end(), {"--direct-join", code.empty() ? lan.str() : "code:" + code});
                if (!code.empty()) args.insert(args.end(), {"--lobby", lobby});
            } else if (code.empty()) {
                args.insert(args.end(), {"--bot-lan", lan.str(), std::to_string(seats)});
            } else {
                args.insert(args.end(), {"--net-join", code, "--lobby", lobby});
            }
            if (rollback) args.insert(args.end(), {"--net-rollback", std::to_string(rollback)});
            args.insert(args.end(), extra_args.begin(), extra_args.end());
            std::vector<const char*> argv;
            for (const auto& arg : args) argv.push_back(arg.c_str());
            argv.push_back(nullptr);
            const auto props = SDL_CreateProperties();
            SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
            SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
            SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
            SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
#ifdef _WIN32
            SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
#endif
            bot.process = SDL_CreateProcessWithProperties(props);
            SDL_DestroyProperties(props);
            if (bot.process) {
                bot.state = State::joining;
                if (bot.fighter == spikebot::Fighter::mikhail && write(bot, spikebot::kAccountOn))
                    bot.mikhail_account = true;
                std::printf("bot: %s joining (PID %lld)\n", bot.name.c_str(),
                            static_cast<long long>(SDL_GetNumberProperty(SDL_GetProcessProperties(bot.process), SDL_PROP_PROCESS_PID_NUMBER, 0)));
            } else {
                bot.state = State::closed;
                bot.reason = "Could not start";
                std::printf("bot: could not start %s: %s\n", bot.name.c_str(), SDL_GetError());
            }
        }
    }

    void poll() {
        for (Bot& bot : bots_) {
            if (!bot.process) continue;
            read_output(bot);
            int exit = 0;
            if (SDL_WaitProcess(bot.process, false, &exit)) {
                read_output(bot);
                std::printf("bot: %s closed (%d)\n", bot.name.c_str(), exit);
                if (bot.state != State::closing && bot.reason.empty())
                    bot.reason = bot.state == State::joining ? "Could not take a seat" : "Disconnected";
                destroy(bot);
            } else if (bot.state == State::closing && std::chrono::steady_clock::now() >= bot.stop_by) {
                SDL_KillProcess(bot.process, true);
            }
        }
    }

    void update_seats(const std::array<net::Session::SeatView, net::kMaxSeats>& seats) {
        for (Bot& bot : bots_) {
            if (bot.state != State::joining && bot.state != State::seated) continue;
            if (bot.in_progress && !bot.seat_ready) continue;
            for (std::size_t seat = 0; seat < seats.size(); ++seat) {
                if (seats[seat].name == bot.name && seats[seat].state == net::Session::SeatView::State::playing) {
                    bot.state = State::seated;
                    bot.seat = seat;
                    if (bot.replacement_token) replacements_[seat].reset();
                    break;
                }
            }
        }
    }

    void update_arcade_seats(const std::vector<std::string>& names) {
        for (auto& bot : bots_) {
            if (bot.state != State::joining || !bot.seat_ready) continue;
            const auto seat = std::find(names.begin(), names.end(), bot.name);
            if (seat == names.end()) continue;
            bot.state = State::seated;
            bot.seat = static_cast<std::size_t>(seat - names.begin());
        }
    }

    int start(const std::vector<std::string>& names) {
        int closed = 0;
        for (Bot& bot : bots_) {
            if (bot.state == State::closed || bot.state == State::closing) {
                if (std::exchange(bot.attempted, false)) ++closed;
                continue;
            }
            bot.attempted = false;
            const auto seat = std::find(names.begin(), names.end(), bot.name);
            if (bot.process && seat != names.end()) {
                bot.state = State::seated;
                bot.seat = static_cast<std::size_t>(seat - names.begin());
            } else {
                stop(bot, "No seat at start");
                ++closed;
            }
        }
        started_ = true;
        return closed;
    }

    void remove(std::size_t seat, const std::string& name, bool allow_replacement = false) {
        for (auto& bot : bots_) {
            if (bot.state == State::seated && bot.seat == seat && bot.name == name) {
                if (allow_replacement) replacements_[seat] = Replacement{name, bot.fighter};
                stop(bot, "Removed by the host");
                return;
            }
        }
    }

    void leave() {
        for (Bot& bot : bots_) {
            bot.attempted = false;
            if (bot.state != State::closed && bot.state != State::closing) stop(bot, "Room left");
        }
        started_ = false;
        selected_ = net::kMaxSeats;
        all_ = false;
        replacements_ = {};
    }

    void shutdown() {
        leave();
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(900);
        while (has_children() && std::chrono::steady_clock::now() < until) {
            poll();
            SDL_Delay(10);
        }
        for (Bot& bot : bots_) {
            if (!bot.process) continue;
            if (SDL_KillProcess(bot.process, true)) SDL_WaitProcess(bot.process, true, nullptr);
            std::printf("bot: %s stopped at shutdown\n", bot.name.c_str());
            destroy(bot);
        }
    }

    // Selection is by room seat, and the only entries here are this owner's own processes.
    bool shortcut(std::size_t key) {
        if (!started_) return false;
        auto in_order = seated();
        if (in_order.empty()) return false;
        if (in_order.size() == 1) selected_ = in_order.front()->seat, all_ = false;
        if (key == 4 && in_order.size() > 1) {
            const auto current = std::find_if(in_order.begin(), in_order.end(), [&](const Bot* b) { return b->seat == selected_; });
            if (all_ || current == in_order.end()) {
                selected_ = in_order.front()->seat;
                all_ = false;
            } else if (current + 1 == in_order.end()) {
                all_ = true;
            } else {
                selected_ = (*(current + 1))->seat;
            }
        } else if (key == 8) {
            all_ = in_order.size() > 1;
        } else if (key >= 5 && key <= 7) {
            const std::size_t seat = key - 4;
            if (std::any_of(in_order.begin(), in_order.end(), [seat](const Bot* b) { return b->seat == seat; }))
                selected_ = seat, all_ = false;
        } else if (key < 4) {
            const auto selected = std::find_if(in_order.begin(), in_order.end(), [&](const Bot* b) { return b->seat == selected_; });
            if (selected == in_order.end()) selected_ = in_order.front()->seat;
            const auto order = static_cast<spikebot::Order>(key);
            for (Bot* bot : in_order) {
                if (all_ || bot->seat == selected_) bot->order = order;
            }
            int forward = 0;
            for (const Bot* bot : in_order) if (bot->order == spikebot::Order::forward) ++forward;
            int rank = 0;
            for (Bot* bot : in_order) {
                const int formation = bot->order == spikebot::Order::forward && forward > 1
                                          ? (forward == 2 ? rank++ * 2 : rank++) : 1;
                const int command = spikebot::message(bot->order, formation);
                if ((all_ || bot->seat == selected_ || bot->requested != command) && write(*bot, command))
                    bot->requested = command;
            }
        }
        return true;
    }

    std::string banner() {
        if (!started_) return {};
        const auto active = seated();
        if (active.empty()) return {};
        if (active.size() == 1) all_ = false, selected_ = active.front()->seat;
        if (!all_ && std::none_of(active.begin(), active.end(), [&](const Bot* b) { return b->seat == selected_; }))
            selected_ = active.front()->seat;
        std::string result;
        for (const Bot* bot : active) {
            if (!all_ && bot->seat != selected_) continue;
            if (!result.empty()) result += "   ";
            result += "BOT P" + std::to_string(bot->seat + 1) + " ";
            result += spikebot::kOrderNames[static_cast<std::size_t>((bot->received - 'a') / 3)];
            if (bot->received != bot->requested) result += " (sending)";
        }
        return all_ ? "ALL BOTS   " + result : result;
    }

private:
    bool mikhail_account_ = false;

    bool has_state(State state) const {
        return std::any_of(bots_.begin(), bots_.end(), [state](const Bot& bot) { return bot.state == state; });
    }

    static bool write(const Bot& bot, int command) {
        if (!bot.process) return false;
        if (auto* input = SDL_GetProcessInput(bot.process)) {
            const auto byte = static_cast<uint8_t>(command);
            return SDL_WriteIO(input, &byte, 1) == 1;
        }
        return false;
    }

    static void read_output(Bot& bot) {
        auto* output = SDL_GetProcessOutput(bot.process);
        if (!output) return;
        char chunk[2048];
        for (int i = 0; i < 8; ++i) {
            const std::size_t size = SDL_ReadIO(output, chunk, sizeof(chunk));
            if (!size) break;
            bot.output.append(chunk, size);
            std::size_t at = 0;
            while (at < bot.output.size()) {
                const auto end = bot.output.find('\n', at);
                if (end == std::string::npos) break;
                std::string_view line(bot.output.data() + at, end - at);
                if (line.ends_with('\r')) line.remove_suffix(1);
                constexpr std::string_view order = "bot-control: order ";
                if (line.starts_with(order)) {
                    int value = 0;
                    const auto [_, error] = std::from_chars(line.data() + order.size(), line.data() + line.size(), value);
                    if (error == std::errc{} && value >= 'a' && value < 'a' + 12) bot.received = value;
                }
                if (line == "bot-control: seated") bot.seat_ready = true;
                if (line.find("no unused cabinet") != std::string_view::npos) bot.reason = "No unused cabinet";
                if (line.find("no Bot replacement is reserved") != std::string_view::npos) bot.reason = "The Bot seat is no longer reserved";
                if (line.find("game is full") != std::string_view::npos || line.find("room is full") != std::string_view::npos)
                    bot.reason = "Room full";
                if (line.find("DIY Game Lab version required.") != std::string_view::npos) bot.reason = "Room requires voice-capable players";
                if (line.find("ROM set incomplete") != std::string_view::npos) bot.reason = "Could not read the ROM set";
                if (line.find("different game or build") != std::string_view::npos ||
                    line.find("another version of the game") != std::string_view::npos) bot.reason = "Room game version differs";
                if (std::getenv("SPIKEOUT_TEST_BOT_LOG"))
                    std::printf("bot %s: %.*s\n", bot.name.c_str(), static_cast<int>(line.size()), line.data());
                at = end + 1;
            }
            bot.output.erase(0, at);
            if (bot.output.size() > 4096) bot.output.clear();
        }
    }

    static void destroy(Bot& bot) {
        SDL_DestroyProcess(bot.process);
        bot.process = nullptr;
        bot.state = State::closed;
        bot.seat = net::kMaxSeats;
    }

    static void stop(Bot& bot, const char* reason) {
        bot.reason = reason;
        bot.seat = net::kMaxSeats;
        if (!bot.process) {
            bot.state = State::closed;
            return;
        }
        write(bot, spikebot::kQuit);
        bot.state = State::closing;
        bot.stop_by = std::chrono::steady_clock::now() + std::chrono::milliseconds(900);
    }

    bool has_children() const {
        return std::any_of(bots_.begin(), bots_.end(), [](const Bot& bot) { return bot.process != nullptr; });
    }

    std::vector<Bot*> seated() {
        std::vector<Bot*> result;
        for (Bot& bot : bots_) if (bot.state == State::seated) result.push_back(&bot);
        std::sort(result.begin(), result.end(), [](const Bot* a, const Bot* b) { return a->seat < b->seat; });
        return result;
    }

    std::array<Bot, kCount> bots_{};
    std::array<std::optional<Replacement>, net::kMaxSeats> replacements_{};
    std::size_t selected_ = net::kMaxSeats;
    bool all_ = false, started_ = false;
};

} // namespace tools
