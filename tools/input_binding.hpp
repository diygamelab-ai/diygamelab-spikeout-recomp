#pragma once

#include "settings.hpp"
#include <optional>
#include "ui/menu.hpp"
#include <span>

namespace tools {

enum class BindingKind { action, voice, bot, menu, hotkey };

struct Binding {
    BindingKind kind;
    bool controller;
    std::size_t player = 0;
    std::size_t index = 0;
    bool operator==(const Binding&) const = default;
};

inline int& binding_value(Settings& s, Binding binding) {
    switch (binding.kind) {
    case BindingKind::action: return (binding.controller ? s.pad_buttons : s.keys)[binding.player][binding.index];
    case BindingKind::voice: return binding.controller ? s.voice_button : s.voice_key;
    case BindingKind::bot: return (binding.controller ? s.bot_buttons : s.bot_keys)[binding.index];
    case BindingKind::menu: return s.pad_menu_button;
    case BindingKind::hotkey: return (binding.controller ? s.hotkey_pads : s.hotkey_keys)[binding.index];
    }
    std::abort();
}

inline constexpr std::array<const char*, 9> kBotBindingNames{
    "Follow me", "Hold here", "Fight freely", "Go ahead", "Cycle Bots",
    "Select P2", "Select P3", "Select P4", "Select all my Bots"};

inline std::string binding_label(Binding binding) {
    switch (binding.kind) {
    case BindingKind::action:
        return "P" + std::to_string(binding.player + 1) + " " + kActionNames[binding.index];
    case BindingKind::voice: return "Push-to-talk";
    case BindingKind::bot: return kBotBindingNames[binding.index];
    case BindingKind::menu: return "Menu";
    case BindingKind::hotkey: return kHotkeyNames[binding.index];
    }
    std::abort();
}

// A shared controller shortcut belongs to both players. Keyboard shortcuts and
// actions are checked together because both players use the same keyboard.
inline std::vector<Binding> binding_owners(Settings& settings, Binding target, int code) {
    std::vector<Binding> owners;
    const auto add = [&](Binding slot) {
        if (slot != target && binding_value(settings, slot) == code) owners.push_back(slot);
    };
    const bool pad = target.controller;
    const bool shared = target.kind == BindingKind::menu || target.kind == BindingKind::hotkey;
    for (std::size_t p = 0; p < settings.pad_buttons.size(); ++p) {
        if (pad && !shared && p != target.player) continue;
        for (std::size_t a = 0; a < kActions; ++a) add({BindingKind::action, pad, p, a});
    }
    const auto voice_player = pad ? static_cast<std::size_t>(settings.voice_pad_player) : 0;
    // Reassigning the single PTT slot to another player replaces that slot.
    if ((!pad || shared || target.player == voice_player) && target.kind != BindingKind::voice)
        add({BindingKind::voice, pad, voice_player});
    if (!pad || shared || target.player == 0)
        for (std::size_t i = 0; i < settings.bot_buttons.size(); ++i) add({BindingKind::bot, pad, 0, i});
    if (pad) add({BindingKind::menu, true});
    for (std::size_t i = 0; i < kHotkeys; ++i) add({BindingKind::hotkey, pad, 0, i});
    return owners;
}

inline void write_binding(Settings& s, Binding slot, int code) {
    binding_value(s, slot) = code;
    if (slot.kind == BindingKind::voice && slot.controller && code)
        s.voice_pad_player = static_cast<int>(slot.player);
    if (slot.kind == BindingKind::bot && slot.controller)
        s.invalid_bot_buttons[slot.index] = false;
}

inline bool allowed_binding(const Settings& s, Binding target, int code) {
    if (target.controller) {
        if (!code || !valid_diy_pad_input(code) || code == pad_button(SDL_GAMEPAD_BUTTON_GUIDE) ||
            code == pad_button(SDL_GAMEPAD_BUTTON_TOUCHPAD)) return false;
        if (target.kind == BindingKind::menu) return menu_button_allowed(s, code);
        if (target.kind == BindingKind::hotkey) return hotkey_pad_allowed(s, target.index, code);
        if (target.kind == BindingKind::voice || target.kind == BindingKind::bot) {
            // The left stick still drives the original movement when no action
            // claims a left-stick axis. It is not a transferable saved binding.
            if (code >= kPadAxis && (code - kPadAxis) / 2 <= SDL_GAMEPAD_AXIS_LEFTY) {
                const auto& actions = s.pad_buttons[target.player];
                return std::any_of(actions.begin(), actions.begin() + kFirstAppeal, [](int button) {
                    return button >= kPadAxis && (button - kPadAxis) / 2 <= SDL_GAMEPAD_AXIS_LEFTY;
                });
            }
        }
        return true;
    }
    if (code <= 0 || code >= SDL_SCANCODE_COUNT || reserved_key(code)) return false;
    return target.kind != BindingKind::hotkey || hotkey_key_allowed(s, target.index, code);
}

inline std::optional<Settings> binding_change(Settings& s, Binding target, int code,
                                              std::span<const Binding> approved) {
    const auto owners = binding_owners(s, target, code);
    if (!std::ranges::equal(owners, approved)) return std::nullopt;
    auto candidate = s;
    for (const auto old : owners) write_binding(candidate, old, 0);
    if (!allowed_binding(candidate, target, code)) return std::nullopt;
    write_binding(candidate, target, code);
    return candidate;
}

// The default choice leaves the existing settings intact.
template<class Confirm>
void confirm_binding(ui::Menu& menu, const std::string& input, Binding target,
                     const std::vector<Binding>& owners, Confirm confirm) {
    std::string labels;
    for (const auto old : owners) {
        if (!labels.empty()) labels += ", ";
        labels += menu.translate(binding_label(old));
    }
    const std::string prompt = input + " " + menu.translate("is currently used by") + " " + labels +
        ". " + menu.translate("Move it to") + " " + menu.translate(binding_label(target)) + "?";
    ui::MenuPage page{"Replace binding?", prompt, {}};
    page.items.push_back({"Cancel", "", {}, {}, [&menu] { menu.pop(); }});
    page.items.push_back({"Replace binding", "", {}, {}, [&menu, confirm = std::move(confirm)] {
        confirm();
        menu.pop();
    }});
    menu.push(std::move(page));
}

inline bool binding_just_pressed(bool held, bool& previously_held) {
    const bool was_held = std::exchange(previously_held, held);
    return held && !was_held;
}

// Matches the original Controls capture thresholds and selected controller.
inline int binding_input(const SDL_Event& e, SDL_JoystickID id, bool axes = true) {
    if (id && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.which == id)
        return pad_button(static_cast<SDL_GamepadButton>(e.gbutton.button));
    if (id && axes && e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e.gaxis.which == id &&
        (e.gaxis.value > 24000 || e.gaxis.value < -24000))
        return pad_axis(static_cast<SDL_GamepadAxis>(e.gaxis.axis), e.gaxis.value > 0);
    return 0;
}

inline int keyboard_binding_input(const SDL_Event& e) {
    return e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat ? e.key.scancode : 0;
}
} // namespace tools
