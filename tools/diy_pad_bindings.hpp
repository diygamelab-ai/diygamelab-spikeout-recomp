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
    if (target.player >= s.pad_buttons.size() || !code || !valid_pad_input(code)) return "Invalid input";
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
    if (target.player >= s.pad_buttons.size() || (code && !valid_pad_input(code))) return false;
    if (target.kind == DiyPadKind::Action) {
        if (target.index < static_cast<std::size_t>(Action::Sword) || target.index >= kActions) return false;
        s.pad_buttons[target.player][target.index] = code;
    } else if (target.kind == DiyPadKind::Voice) {
        s.voice_button = code;
        s.voice_pad_player = static_cast<int>(target.player);
    } else if (target.kind == DiyPadKind::Bot) {
        if (target.player != 0 || target.index >= s.bot_buttons.size()) return false;
        s.bot_buttons[target.index] = code;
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
    if (!pad || !code || !valid_pad_input(code)) return false;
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
public:
    DiyBotPresses observe(const Settings& s, SDL_Gamepad* pad, const SDL_Event& event) {
        DiyBotPresses result;
        const auto id = pad ? SDL_GetGamepadID(pad) : 0;
        if (id != source_) { held_.fill(false); source_ = id; }
        if (!id) return result;
        const auto update = [&](int code, bool down) {
            if (!code || !valid_pad_input(code)) return;
            const bool pressed = down && !held_[static_cast<std::size_t>(code)];
            held_[static_cast<std::size_t>(code)] = down;
            if (pressed)
                for (std::size_t i = 0; i < s.bot_buttons.size(); ++i)
                    if (s.bot_buttons[i] == code) result.codes[i] = code;
        };
        if ((event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) &&
            event.gbutton.which == id) {
            update(pad_button(static_cast<SDL_GamepadButton>(event.gbutton.button)), event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
            result.opens_original_menu = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
                SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK) && SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START);
        } else if (event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && event.gaxis.which == id) {
            const auto axis = static_cast<SDL_GamepadAxis>(event.gaxis.axis);
            update(pad_axis(axis, false), event.gaxis.value < -16000);
            update(pad_axis(axis, true), event.gaxis.value > 16000);
        }
        result.source = id;
        return result;
    }
private:
    SDL_JoystickID source_ = 0;
    std::array<bool, kPadAxis + SDL_GAMEPAD_AXIS_COUNT * 2> held_{};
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
    if (controller) s.bot_buttons[index] = 0;
    else s.bot_keys[index] = 0;
}
} // namespace tools
