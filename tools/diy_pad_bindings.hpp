#pragma once

#include "settings.hpp"

namespace tools {
// Only DIY bindings use this policy. Original menu/hotkey handling stays intact.
enum class DiyPadKind { Action, Voice, Bot };
struct DiyPadTarget {
    DiyPadKind kind;
    std::size_t player;
    std::size_t index = 0;
};
inline std::string diy_pad_occupied(const Settings& s, DiyPadTarget target, int code) {
    if (target.player >= s.pad_buttons.size() || !code || !valid_diy_pad_input(code)) return "Invalid input";
    // These original shortcuts really execute outside the menu, even with no saved Menu binding.
    if (code == pad_button(SDL_GAMEPAD_BUTTON_GUIDE) || code == pad_button(SDL_GAMEPAD_BUTTON_TOUCHPAD))
        return "Menu";
    const auto& actions = s.pad_buttons[target.player];
    // Existing game bindings make the original shortcuts yield on this controller.
    // Re-selecting an existing binding and runtime reads must resolve overlap the same way.
    const bool owns_action = target.kind == DiyPadKind::Action && target.index < actions.size() &&
        actions[target.index] == code;
    if (!owns_action) {
        if (code == s.pad_menu_button) return "Menu";
        for (std::size_t h = 0; h < kHotkeys; ++h)
            if (s.hotkey_pads[h] == code) return kHotkeyNames[h];
    }
    for (std::size_t a = 0; a < actions.size(); ++a)
        if (actions[a] == code && !(target.kind == DiyPadKind::Action && target.index == a)) return kActionNames[a];
    if (!owns_action && target.player == static_cast<std::size_t>(s.voice_pad_player) && code == s.voice_button && target.kind != DiyPadKind::Voice)
        return "Push-to-talk";
    const bool owns_voice = target.kind == DiyPadKind::Voice &&
        target.player == static_cast<std::size_t>(s.voice_pad_player) && s.voice_button == code;
    // The existing voice binding historically wins over a duplicate Bot binding.
    if (!owns_action && !owns_voice && target.player == 0) {
        const auto first = std::find(s.bot_buttons.begin(), s.bot_buttons.end(), code);
        if (first != s.bot_buttons.end() &&
            !(target.kind == DiyPadKind::Bot && target.index == static_cast<std::size_t>(first - s.bot_buttons.begin())))
            return "Bot command"; // Preserve the old event handler's first-match resolution for saved duplicates.
    }
    if (code >= kPadAxis) {
        const auto axis = static_cast<SDL_GamepadAxis>((code - kPadAxis) / 2);
        if (axis == SDL_GAMEPAD_AXIS_LEFTX || axis == SDL_GAMEPAD_AXIS_LEFTY) {
            // The original left-stick movement is an actual use, not a button-name blacklist.
            bool movement = true;
            for (std::size_t a = 0; a < kFirstAppeal; ++a)
                if (actions[a] >= kPadAxis && (actions[a] - kPadAxis) / 2 <= SDL_GAMEPAD_AXIS_LEFTY) movement = false;
            if (target.kind == DiyPadKind::Action && target.index < kFirstAppeal) movement = false;
            if (movement) return "Movement";
        }
    }
    return {};
}
struct DiyPadIssue {
    std::string owner;
    std::string consequence; // Nonempty when this change would invalidate an existing binding.
    explicit operator bool() const { return !owner.empty(); }
};
inline bool write_diy_pad_value(Settings& s, DiyPadTarget target, int code) {
    if (target.player >= s.pad_buttons.size() || (code && !valid_diy_pad_input(code))) return false;
    if (target.kind == DiyPadKind::Action) {
        if (target.index < static_cast<std::size_t>(Action::Sword) || target.index >= kActions) return false;
        s.pad_buttons[target.player][target.index] = code;
    } else if (target.kind == DiyPadKind::Voice) {
        s.voice_button = code;
        s.voice_pad_player = static_cast<int>(target.player);
    } else if (target.kind == DiyPadKind::Bot) {
        if (target.player != 0 || target.index >= s.bot_buttons.size()) return false;
        s.bot_buttons[target.index] = code;
        s.invalid_bot_buttons[target.index] = false;
    } else return false;
    return true;
}
inline DiyPadIssue diy_pad_assignment_issue(const Settings& s, DiyPadTarget target, int code) {
    Settings candidate = s;
    if (!write_diy_pad_value(candidate, target, code)) return {"Invalid input", {}};
    if (code) {
        const auto occupied = diy_pad_occupied(s, target, code);
        if (!occupied.empty()) return {occupied, {}};
    }
    const auto newly_blocked = [&](DiyPadTarget other, int input) -> std::string {
        if (!input || (other.kind == target.kind && other.player == target.player && other.index == target.index)) return {};
        if (!diy_pad_occupied(s, other, input).empty()) return {}; // An old conflict must not lock unrelated edits.
        return diy_pad_occupied(candidate, other, input);
    };
    for (std::size_t a = static_cast<std::size_t>(Action::Sword); a < kActions; ++a) {
        auto reason = newly_blocked({DiyPadKind::Action, target.player, a}, s.pad_buttons[target.player][a]);
        if (!reason.empty()) return {kActionNames[a], reason};
    }
    if (target.player == static_cast<std::size_t>(s.voice_pad_player)) {
        auto reason = newly_blocked({DiyPadKind::Voice, target.player}, s.voice_button);
        if (!reason.empty()) return {"Push-to-talk", reason};
    }
    if (target.player == 0)
        for (std::size_t i = 0; i < s.bot_buttons.size(); ++i) {
            auto reason = newly_blocked({DiyPadKind::Bot, 0, i}, s.bot_buttons[i]);
            if (!reason.empty()) return {"Bot command", reason};
        }
    return {};
}
inline bool assign_diy_pad(Settings& s, DiyPadTarget target, int code) {
    return !diy_pad_assignment_issue(s, target, code) && write_diy_pad_value(s, target, code);
}
template <class Menu>
inline void show_diy_pad_issue(Menu& menu, const DiyPadIssue& issue) {
    if (issue.consequence.empty())
        menu.set_capture_prompt(menu.translate("That control is already used by") + " " + menu.translate(issue.owner) + ".");
    else
        menu.set_capture_prompt(menu.translate("This change would conflict with") + " " + menu.translate(issue.owner) +
            " (" + menu.translate(issue.consequence) + ").");
}
inline int diy_pad_event(const SDL_Event& event, SDL_JoystickID id) {
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.which == id)
        return pad_button(static_cast<SDL_GamepadButton>(event.gbutton.button));
    if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && event.gaxis.which == id &&
        (event.gaxis.value > 24000 || event.gaxis.value < -24000))
        return pad_axis(static_cast<SDL_GamepadAxis>(event.gaxis.axis), event.gaxis.value > 0);
    return 0;
}
inline bool diy_pad_held(SDL_Gamepad* pad, int code) {
    if (!pad || !code || !valid_diy_pad_input(code)) return false;
    if (code < kPadAxis) return SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(code - 1));
    const auto axis = static_cast<SDL_GamepadAxis>((code - kPadAxis) / 2);
    const int value = SDL_GetGamepadAxis(pad, axis);
    return (code - kPadAxis) % 2 ? value > 16000 : value < -16000;
}
// Shared by the running game and event-driven virtual-controller tests.
inline bool diy_pad_active(const Settings& s, DiyPadTarget target, SDL_Gamepad* pad, int code) {
    return diy_pad_occupied(s, target, code).empty() && diy_pad_held(pad, code);
}
template <class Menu, class Changed>
inline void capture_diy_pad(Menu& menu, Settings& settings, DiyPadTarget target, SDL_JoystickID id,
                            std::string prompt, Changed changed) {
    menu.capture(std::move(prompt), [&, target, id, changed](const SDL_Event& event) {
        // Preserve the original Controls capture's Guide cancellation.
        if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.which == id &&
            event.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE) return true;
        const int code = diy_pad_event(event, id);
        if (!code) return false;
        const auto issue = diy_pad_assignment_issue(settings, target, code);
        if (issue) {
            show_diy_pad_issue(menu, issue);
            return false;
        }
        if (!assign_diy_pad(settings, target, code)) return false;
        changed();
        return true;
    });
}
struct DiyBotPresses {
    SDL_JoystickID source = 0;
    std::array<int, 9> codes{};
    bool opens_original_menu = false;
};
class DiyBotEvents {
    using Held = std::array<bool, kPadAxis + SDL_GAMEPAD_AXIS_COUNT * 2>;
    static Held snapshot(SDL_Gamepad* pad) {
        Held state{};
        for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b)
            state[static_cast<std::size_t>(1 + b)] = SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(b));
        for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; ++a) {
            const int value = SDL_GetGamepadAxis(pad, static_cast<SDL_GamepadAxis>(a));
            state[static_cast<std::size_t>(kPadAxis + a * 2)] = value < -16000;
            state[static_cast<std::size_t>(kPadAxis + a * 2 + 1)] = value > 16000;
        }
        return state;
    }
public:
    // Called from the DIY update before polling. Prime new connections and paired-device transitions;
    // never re-sample established input on every frame, which would lose queued short taps.
    void synchronize(const std::vector<SDL_Gamepad*>& connected, SDL_Gamepad* selected) {
        for (auto* pad : connected)
            if (pad && !held_.contains(SDL_GetGamepadID(pad))) held_.emplace(SDL_GetGamepadID(pad), snapshot(pad));
        for (auto it = held_.begin(); it != held_.end();) {
            const bool exists = std::any_of(connected.begin(), connected.end(), [&](auto* pad) {
                return pad && SDL_GetGamepadID(pad) == it->first;
            });
            if (!exists) it = held_.erase(it); else ++it;
        }
        const auto id = selected ? SDL_GetGamepadID(selected) : 0;
        if (id != selected_) {
            if (id) held_[id] = snapshot(selected);
            selected_ = id;
        }
    }
    DiyBotPresses observe(const Settings& s, SDL_Gamepad* pad, const SDL_Event& event) {
        DiyBotPresses result;
        SDL_JoystickID id = 0;
        if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) id = event.gbutton.which;
        else if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) id = event.gaxis.which;
        else if (event.type == SDL_EVENT_GAMEPAD_ADDED) id = event.gdevice.which;
        if (!id) return result;
        auto* source = SDL_GetGamepadFromID(id);
        if (!source) return result;
        auto it = held_.find(id);
        if (it == held_.end()) it = held_.emplace(id, snapshot(source)).first;
        auto& state = it->second;
        const auto selected = pad ? SDL_GetGamepadID(pad) : 0;
        const auto update = [&](int code, bool down) {
            if (!code || !valid_diy_pad_input(code)) return;
            const bool pressed = down && !state[static_cast<std::size_t>(code)];
            state[static_cast<std::size_t>(code)] = down;
            if (pressed && id == selected)
                for (std::size_t i = 0; i < s.bot_buttons.size(); ++i)
                    if (s.bot_buttons[i] == code) result.codes[i] = code;
        };
        if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
            update(pad_button(static_cast<SDL_GamepadButton>(event.gbutton.button)), event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
            result.opens_original_menu = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
                SDL_GetGamepadButton(source, SDL_GAMEPAD_BUTTON_BACK) && SDL_GetGamepadButton(source, SDL_GAMEPAD_BUTTON_START);
        } else if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) {
            const auto axis = static_cast<SDL_GamepadAxis>(event.gaxis.axis);
            update(pad_axis(axis, false), event.gaxis.value < -16000);
            update(pad_axis(axis, true), event.gaxis.value > 16000);
        }
        result.source = id;
        return result;
    }
private:
    SDL_JoystickID selected_ = 0;
    std::map<SDL_JoystickID, Held> held_;
};
template <class Fire>
inline bool dispatch_diy_bot(const Settings& s, SDL_Gamepad* pad, const DiyBotPresses& presses, bool enabled, Fire fire) {
    if (!enabled || !pad || presses.source != SDL_GetGamepadID(pad) || presses.opens_original_menu) return false;
    bool handled = false;
    for (std::size_t i = 0; i < presses.codes.size(); ++i) {
        const int code = presses.codes[i];
        if (code && s.bot_buttons[i] == code && diy_pad_occupied(s, {DiyPadKind::Bot, 0, i}, code).empty())
            handled = fire(i) || handled;
    }
    return handled;
}
inline void clear_diy_bot(Settings& s, std::size_t index, bool controller) {
    if (controller) { s.bot_buttons[index] = 0; s.invalid_bot_buttons[index] = false; }
    else s.bot_keys[index] = 0;
}
template <class Menu>
inline std::string diy_pad_status_suffix(Menu& menu, const Settings& s, DiyPadTarget target, int code) {
    if (!code) return {};
    const auto reason = diy_pad_occupied(s, target, code);
    return reason.empty() ? std::string{} : " (" + menu.translate("used by") + " " + menu.translate(reason) + ")";
}
struct DiyPadStatus {
    DiyPadTarget target;
    int code;
    std::string reason;
};
inline std::vector<DiyPadStatus> diy_pad_statuses(const Settings& s) {
    std::vector<DiyPadStatus> result;
    const auto add = [&](DiyPadTarget target, int code) {
        if (code) result.push_back({target, code, diy_pad_occupied(s, target, code)});
    };
    for (std::size_t p = 0; p < s.pad_buttons.size(); ++p)
        for (std::size_t a = static_cast<std::size_t>(Action::Sword); a < kActions; ++a)
            add({DiyPadKind::Action, p, a}, s.pad_buttons[p][a]);
    add({DiyPadKind::Voice, static_cast<std::size_t>(s.voice_pad_player)}, s.voice_button);
    for (std::size_t i = 0; i < s.bot_buttons.size(); ++i) add({DiyPadKind::Bot, 0, i}, s.bot_buttons[i]);
    return result;
}
class DiyPadStatusChanges {
public:
    std::vector<std::string> update(const Settings& s) {
        auto current = diy_pad_statuses(s);
        std::vector<std::string> messages;
        if (ready_)
            for (const auto& now : current) {
                const auto old = std::find_if(previous_.begin(), previous_.end(), [&](const auto& entry) {
                    return entry.target.kind == now.target.kind && entry.target.player == now.target.player &&
                        entry.target.index == now.target.index && entry.code == now.code;
                });
                if (old == previous_.end() || now.reason.empty() || old->reason == now.reason) continue;
                const std::string label = now.target.kind == DiyPadKind::Action ? kActionNames[now.target.index] :
                    now.target.kind == DiyPadKind::Voice ? "Push-to-talk" : "Bot command " + std::to_string(now.target.index + 1);
                messages.push_back("P" + std::to_string(now.target.player + 1) + " " + label + ": used by " + now.reason);
            }
        previous_ = std::move(current); ready_ = true;
        return messages;
    }
private:
    bool ready_ = false;
    std::vector<DiyPadStatus> previous_;
};
} // namespace tools
