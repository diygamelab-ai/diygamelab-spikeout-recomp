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

inline constexpr auto kFirstDiyAction = static_cast<std::size_t>(Action::Sword);

inline bool diy_binding(Binding slot) {
    return slot.kind == BindingKind::voice || slot.kind == BindingKind::bot ||
        (slot.kind == BindingKind::action && slot.index >= kFirstDiyAction);
}

inline bool left_stick_input(int code) {
    return code >= kPadAxis && (code - kPadAxis) / 2 <= SDL_GAMEPAD_AXIS_LEFTY;
}

inline bool automatic_left_stick(const Settings& s, std::size_t player) {
    // Match pad_actions: explicit bindings before the appeal slots take over the stick.
    const auto& actions = s.pad_buttons[player];
    return std::none_of(actions.begin(), actions.begin() + kFirstAppeal, left_stick_input);
}

inline std::string_view fixed_diy_input(const Settings& s, Binding slot, int code) {
    if (!diy_binding(slot)) return {};
    if (!slot.controller && code == SDL_SCANCODE_TAB) return "Tab is used by the game to run fast.";
    if (slot.controller && left_stick_input(code) && automatic_left_stick(s, slot.player))
        return "The left stick is used for movement.";
    return {};
}

inline bool allowed_binding(const Settings& s, Binding target, int code) {
    if (!fixed_diy_input(s, target, code).empty()) return false;
    if (target.controller) {
        if (!code || !valid_diy_pad_input(code) || code == pad_button(SDL_GAMEPAD_BUTTON_GUIDE) ||
            code == pad_button(SDL_GAMEPAD_BUTTON_TOUCHPAD)) return false;
        if (target.kind == BindingKind::menu) return menu_button_allowed(s, code);
        if (target.kind == BindingKind::hotkey) return hotkey_pad_allowed(s, target.index, code);
        return true;
    }
    if (code <= 0 || code >= SDL_SCANCODE_COUNT || reserved_key(code)) return false;
    return target.kind != BindingKind::hotkey || hotkey_key_allowed(s, target.index, code);
}

// Restoring original bindings or returning the stick to automatic movement can
// take inputs back from DIY. List those assignments before applying anything.
inline std::vector<Binding> displaced_diy_bindings(const Settings& before, Settings& next,
                                                   bool pad, std::size_t player, bool reset) {
    std::vector<Binding> displaced;
    const auto check = [&](Binding slot) {
        const int code = binding_value(next, slot);
        if (!code) return;
        const bool stick_reclaimed = pad && left_stick_input(code) &&
            (reset || !automatic_left_stick(before, player)) && automatic_left_stick(next, player);
        const auto owners = reset ? binding_owners(next, slot, code) : std::vector<Binding>{};
        const bool restored_owner = std::ranges::any_of(owners, [&](Binding owner) {
            return owner.kind == BindingKind::hotkey ||
                (owner.kind == BindingKind::action && owner.player == player && !diy_binding(owner));
        });
        if (stick_reclaimed || restored_owner) displaced.push_back(slot);
    };
    for (std::size_t p = 0; p < next.keys.size(); ++p) {
        if (pad && p != player) continue;
        for (std::size_t a = kFirstDiyAction; a < kActions; ++a)
            check({BindingKind::action, pad, p, a});
    }
    if (!pad || next.voice_pad_player == static_cast<int>(player))
        check({BindingKind::voice, pad, pad ? player : 0});
    if (!pad || player == 0)
        for (std::size_t i = 0; i < kBotBindingNames.size(); ++i)
            check({BindingKind::bot, pad, 0, i});
    return displaced;
}

inline Settings original_binding_defaults(Settings next, bool pad, std::size_t player) {
    const auto defaults = Settings::defaults();
    if (pad) {
        std::copy_n(defaults.pad_buttons[player].begin(), kFirstDiyAction, next.pad_buttons[player].begin());
        next.pad_menu_button = 0;
        next.hotkey_pads = {};
    } else {
        std::copy_n(defaults.keys[player].begin(), kFirstDiyAction, next.keys[player].begin());
        next.hotkey_keys = {};
        auto original = next;
        for (auto& keys : original.keys) std::fill(keys.begin() + kFirstDiyAction, keys.end(), 0);
        for (std::size_t h = 0; h < kHotkeys; ++h)
            if (hotkey_key_allowed(original, h, kDefaultHotkeys[h]))
                next.hotkey_keys[h] = original.hotkey_keys[h] = kDefaultHotkeys[h];
    }
    return next;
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

inline std::string binding_labels(ui::Menu& menu, const std::vector<Binding>& slots) {
    std::string labels;
    for (const auto slot : slots) {
        if (!labels.empty()) labels += ", ";
        labels += menu.translate(binding_label(slot));
    }
    return labels;
}

// The default choice leaves the existing settings intact.
template<class Confirm>
void confirm_binding_change(ui::Menu& menu, std::string prompt, Confirm confirm) {
    ui::MenuPage page{"Replace binding?", std::move(prompt), {}};
    page.items.push_back({"Cancel", "", {}, {}, [&menu] { menu.pop(); }});
    page.items.push_back({"Replace binding", "", {}, {}, [&menu, confirm = std::move(confirm)] {
        confirm();
        menu.pop();
    }});
    menu.push(std::move(page));
}

template<class Confirm>
void confirm_binding(ui::Menu& menu, const std::string& input, Binding target,
                     const std::vector<Binding>& owners, Confirm confirm) {
    confirm_binding_change(menu, input + " " + menu.translate("is currently used by") + " " +
        binding_labels(menu, owners) + ". " + menu.translate("Move it to") + " " +
        menu.translate(binding_label(target)) + "?", std::move(confirm));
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
