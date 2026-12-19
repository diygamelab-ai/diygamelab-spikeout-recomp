#pragma once

#include "settings.hpp"
#include <chrono>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include "ui/menu.hpp"
#include <span>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace tools {

enum class BindingKind { action, voice, bot, menu, hotkey };

struct Binding {
    BindingKind kind;
    bool controller;
    std::size_t player = 0;
    std::size_t index = 0;
    bool operator==(const Binding&) const = default;
};

template<class S>
auto& binding_value(S& s, Binding binding) {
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
inline std::vector<Binding> binding_owners(const Settings& settings, Binding target, int code) {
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

inline bool diy_binding_has_conflict(const Settings& s, Binding slot, int code) {
    return code && !binding_owners(s, slot, code).empty();
}

inline bool automatic_left_stick(const Settings& s, std::size_t player) {
    // Match pad_actions for the assignments that will actually reach gameplay.
    const auto& actions = s.pad_buttons[player];
    if (std::any_of(actions.begin(), actions.begin() + kFirstDiyAction, left_stick_input)) return false;
    for (std::size_t a = kFirstDiyAction; a < kFirstAppeal; ++a)
        if (left_stick_input(actions[a]) &&
            !diy_binding_has_conflict(s, {BindingKind::action, true, player, a}, actions[a])) return false;
    return true;
}

inline std::string_view fixed_diy_input(const Settings& s, Binding slot, int code) {
    if (!diy_binding(slot)) return {};
    if (!slot.controller && code == SDL_SCANCODE_TAB) return "Tab is used by the game to run fast.";
    if ((!slot.controller && reserved_key(code)) ||
        (slot.controller && (code == pad_button(SDL_GAMEPAD_BUTTON_GUIDE) ||
                             code == pad_button(SDL_GAMEPAD_BUTTON_TOUCHPAD))))
        return "That control is reserved by the game.";
    if (slot.controller && left_stick_input(code) && automatic_left_stick(s, slot.player))
        return "The left stick is used for movement.";
    return {};
}

inline std::string_view diy_binding_problem(const Settings& s, Binding slot, int code) {
    if (!code || !diy_binding(slot)) return {};
    if (const auto fixed = fixed_diy_input(s, slot, code); !fixed.empty()) return fixed;
    if (diy_binding_has_conflict(s, slot, code)) return "conflicting binding";
    return {};
}

inline auto gameplay_buttons_with_diy(const Settings& s, std::size_t player) {
    auto buttons = s.pad_buttons[player];
    for (std::size_t i = kFirstDiyAction; i < buttons.size(); ++i)
        if (!diy_binding_problem(s, {BindingKind::action, true, player, i}, buttons[i]).empty()) buttons[i] = 0;
    return buttons;
}

inline bool binding_controller_current(const std::array<SDL_Gamepad*, 2>& pads, std::size_t player, SDL_JoystickID id) {
    return !id || (pads[player] && SDL_GetGamepadID(pads[player]) == id && SDL_GamepadConnected(pads[player]));
}

class ControllerMappingRevisions {
public:
    void observe(const SDL_Event& event) {
        if (event.type == SDL_EVENT_GAMEPAD_REMAPPED) revisions_[event.gdevice.which] = ++next_;
        else if (event.type == SDL_EVENT_GAMEPAD_REMOVED) revisions_.erase(event.gdevice.which);
    }

    std::uint64_t for_device(SDL_JoystickID id) const {
        const auto it = revisions_.find(id);
        return it == revisions_.end() ? 0 : it->second;
    }

private:
    std::map<SDL_JoystickID, std::uint64_t> revisions_;
    std::uint64_t next_ = 0;
};

struct ControllerBindingReview {
    SDL_JoystickID id;
    std::uint64_t revision;
    std::optional<std::string> mapping;

    ControllerBindingReview(SDL_Gamepad* pad, std::uint64_t generation)
        : id(pad ? SDL_GetGamepadID(pad) : 0), revision(generation), mapping(current_mapping(pad)) {}

    bool current(const std::array<SDL_Gamepad*, 2>& pads, std::size_t player, std::uint64_t generation) const {
        return !id || (mapping && binding_controller_current(pads, player, id) && generation == revision &&
                       mapping == current_mapping(pads[player]));
    }

private:
    static std::optional<std::string> current_mapping(SDL_Gamepad* pad) {
        if (char* raw = pad ? SDL_GetGamepadMapping(pad) : nullptr) {
            std::string result(raw);
            SDL_free(raw);
            return result;
        }
        return std::nullopt;
    }
};

inline std::optional<bool> voice_binding_sample(bool key_assigned, bool key_down, bool pad_connected,
                                                std::optional<bool> pad_down) {
    if (key_down) return true;
    if (pad_connected) return pad_down;
    if (key_assigned) return false;
    return std::nullopt;
}

inline std::vector<int> binding_codes(const Settings& s, const std::vector<Binding>& slots) {
    std::vector<int> codes;
    codes.reserve(slots.size());
    for (auto slot : slots) codes.push_back(binding_value(s, slot));
    return codes;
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
            (reset || (!automatic_left_stick(before, player) && automatic_left_stick(next, player)));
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

inline std::optional<std::string> read_binding_file(std::FILE* file) {
    if (std::fseek(file, 0, SEEK_SET) != 0) return std::nullopt;
    std::array<char, 4096> buffer{};
    std::string text;
    while (const auto count = std::fread(buffer.data(), 1, buffer.size(), file))
        text.append(buffer.data(), count);
    if (std::ferror(file)) return std::nullopt;
    return text;
}

inline bool write_binding_file(std::FILE* file, std::string_view text) {
    if (std::fseek(file, 0, SEEK_SET) != 0 ||
        std::fwrite(text.data(), 1, text.size(), file) != text.size() ||
        std::fflush(file) != 0) return false;
#ifdef _WIN32
    return _chsize_s(_fileno(file), text.size()) == 0;
#else
    return ::ftruncate(::fileno(file), static_cast<off_t>(text.size())) == 0;
#endif
}

// The rename path remains the default. Only directory access restrictions
// permit an in-place write to an existing file that the OS opened for editing.
inline bool save_binding_edit(const std::filesystem::path& path, const Settings& next) {
    namespace fs = std::filesystem;
    std::error_code error;
    const auto destination = fs::weakly_canonical(path, error);
    if (error) return false;
    std::unique_ptr<std::FILE, decltype(&std::fclose)> original(nullptr, &std::fclose);
    if (fs::exists(destination, error)) {
        if (!fs::is_regular_file(destination, error) || error) return false;
#ifdef _WIN32
        original.reset(_wfopen(destination.c_str(), L"r+b"));
#else
        original.reset(std::fopen(destination.c_str(), "r+b"));
#endif
        if (!original) return false;
    }
    if (error) return false;

    auto temporary = destination;
    temporary += ".bindings-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    if (!fs::create_directory(temporary, error)) {
        if (!original || (error != std::errc::permission_denied &&
            error != std::errc::operation_not_permitted && error != std::errc::read_only_file_system)) return false;
        const auto previous = read_binding_file(original.get());
        if (!previous) return false;
        const auto replacement = settings_text(next);
        if (write_binding_file(original.get(), replacement) &&
            read_binding_file(original.get()) == replacement) return true;
        std::clearerr(original.get());
        write_binding_file(original.get(), *previous);
        return false;
    }
    original.reset(); // Windows cannot replace an open destination.
    const auto staged = temporary / "settings.ini";
    bool complete = save_settings(staged, next);
    if (complete) {
        std::ifstream in(staged);
        const std::string written{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        complete = in.is_open() && !in.bad() && written == settings_text(next);
    }
    if (complete && fs::exists(destination, error)) {
        const auto permissions = fs::status(destination, error).permissions();
        if (!error) fs::permissions(staged, permissions, error);
    }
    if (complete && !error) fs::rename(staged, destination, error);
    const bool committed = complete && !error;
    fs::remove(staged, error);
    fs::remove(temporary, error);
    return committed;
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

// SDL records order only. The current gameplay sample still decides which
// commands are down, and a held input without a known edge has no SDL rank.
class BotPressOrder {
public:
    void player_pad(SDL_JoystickID id) {
        if (pad_selected_ && pad_ == id) return;
        if (pad_selected_) pad_since_ = next_;
        pad_ = id;
        pad_selected_ = true;
        previously_pad_held_.fill(false);
    }

    void observe(const SDL_Event& e, int axis_threshold) {
        switch (e.type) {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            if (!e.key.repeat) record(0, e.key.scancode, e.type == SDL_EVENT_KEY_DOWN);
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            record(e.gbutton.which, pad_button(static_cast<SDL_GamepadButton>(e.gbutton.button)),
                e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            const auto axis = static_cast<SDL_GamepadAxis>(e.gaxis.axis);
            record(e.gaxis.which, pad_axis(axis, false), e.gaxis.value < -axis_threshold);
            record(e.gaxis.which, pad_axis(axis, true), e.gaxis.value > axis_threshold);
            break;
        }
        case SDL_EVENT_GAMEPAD_REMOVED:
        case SDL_EVENT_GAMEPAD_REMAPPED:
            clear_device(e.gdevice.which);
            if (e.gdevice.which == pad_) {
                pad_since_ = next_;
                previously_pad_held_.fill(false);
            }
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            clear_device(0);
            break;
        default:
            break;
        }
    }

    template<class Held, class Dispatch>
    void dispatch(const Settings& s, SDL_JoystickID pad, bool enabled, Held held, Dispatch fire) {
        std::array<std::pair<std::uint64_t, std::size_t>, kBotBindingNames.size()> pending{};
        auto end = pending.begin();
        player_pad(pad);
        for (std::size_t i = 0; i < previously_key_held_.size(); ++i) {
            const bool key_down = enabled && held(Binding{BindingKind::bot, false, 0, i});
            const auto pad_rank = rank(pad, s.bot_buttons[i]);
            const bool pad_down = enabled && pad &&
                (!pad_since_ || (pad_rank != unknown && pad_rank >= *pad_since_)) &&
                held(Binding{BindingKind::bot, true, 0, i});
            const bool already_held = (key_down && previously_key_held_[i]) ||
                                      (pad_down && previously_pad_held_[i]);
            previously_key_held_[i] = key_down;
            previously_pad_held_[i] = pad_down;
            if ((key_down || pad_down) && !already_held) {
                const auto key_rank = key_down ? rank(0, s.bot_keys[i]) : unknown;
                *end++ = {std::min(key_rank, pad_down ? pad_rank : unknown), i};
            }
        }
        std::stable_sort(pending.begin(), end, [](auto a, auto b) { return a.first < b.first; });
        for (auto it = pending.begin(); it != end; ++it) fire(it->second);
    }

private:
    static constexpr auto unknown = std::numeric_limits<std::uint64_t>::max();
    std::map<std::pair<SDL_JoystickID, int>, std::uint64_t> presses_;
    std::array<bool, kBotBindingNames.size()> previously_key_held_{}, previously_pad_held_{};
    std::optional<std::uint64_t> pad_since_;
    SDL_JoystickID pad_ = 0;
    bool pad_selected_ = false;
    std::uint64_t next_ = 0;

    void record(SDL_JoystickID id, int code, bool down) {
        const auto input = std::pair{id, code};
        if (down) {
            if (const auto [it, inserted] = presses_.try_emplace(input, next_); inserted) ++next_;
        } else presses_.erase(input);
    }

    void clear_device(SDL_JoystickID id) {
        std::erase_if(presses_, [id](const auto& entry) { return entry.first.first == id; });
    }

    std::uint64_t rank(SDL_JoystickID id, int code) const {
        const auto it = presses_.find({id, code});
        return it == presses_.end() ? unknown : it->second;
    }
};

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
