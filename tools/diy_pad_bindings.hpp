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
    if (code == s.pad_menu_button) return "Menu";
    for (std::size_t h = 0; h < kHotkeys; ++h)
        if (s.hotkey_pads[h] == code) return kHotkeyNames[h];
    const auto& actions = s.pad_buttons[target.player];
    for (std::size_t a = 0; a < actions.size(); ++a)
        if (actions[a] == code && !(target.kind == DiyPadKind::Action && target.index == a)) return kActionNames[a];
    if (target.player == static_cast<std::size_t>(s.voice_pad_player) && code == s.voice_button && target.kind != DiyPadKind::Voice)
        return "Push-to-talk";
    if (target.player == 0)
        for (std::size_t i = 0; i < s.bot_buttons.size(); ++i)
            if (s.bot_buttons[i] == code && !(target.kind == DiyPadKind::Bot && target.index == i)) return "Bot command";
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
inline bool assign_diy_pad(Settings& s, DiyPadTarget target, int code) {
    if (!diy_pad_occupied(s, target, code).empty()) return false;
    if (target.kind == DiyPadKind::Action) {
        if (target.index < static_cast<std::size_t>(Action::Sword) || target.index >= kActions) return false;
        s.pad_buttons[target.player][target.index] = code;
    } else if (target.kind == DiyPadKind::Voice) {
        s.voice_button = code;
        s.voice_pad_player = static_cast<int>(target.player);
    } else {
        if (target.player != 0 || target.index >= s.bot_buttons.size()) return false;
        s.bot_buttons[target.index] = code;
    }
    return true;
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
        const auto occupied = diy_pad_occupied(settings, target, code);
        if (!occupied.empty()) {
            menu.set_capture_prompt(menu.translate("That control is already used by") + " " + menu.translate(occupied) + ".");
            return false;
        }
        if (!assign_diy_pad(settings, target, code)) return false;
        changed();
        return true;
    });
}
inline bool diy_bot_press(const Settings& s, std::size_t index, SDL_Gamepad* pad, bool enabled, bool& was_down) {
    const int code = s.bot_buttons[index];
    const bool down = diy_pad_held(pad, code);
    const bool fire = enabled && down && !was_down && diy_pad_occupied(s, {DiyPadKind::Bot, 0, index}, code).empty();
    was_down = down;
    return fire;
}
inline void clear_diy_bot(Settings& s, std::size_t index, bool controller) {
    if (controller) s.bot_buttons[index] = 0;
    else s.bot_keys[index] = 0;
}
} // namespace tools
