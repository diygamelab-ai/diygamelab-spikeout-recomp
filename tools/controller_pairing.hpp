#pragma once

#include "instance_session.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <optional>
#include <string>
#include <vector>
#include <string_view>

namespace tools {

// SDL IDs are process-local. Use a backend path that identifies a connected
// device on the host. An unidentified device cannot safely be claimed.
inline std::string_view controller_key(SDL_Gamepad* pad) {
    const char* path = SDL_GetGamepadPath(pad);
    if (!path) return {};
    const std::string_view key = path;
#if defined(__APPLE__)
    return key.starts_with("DevSrvsID:") && key.size() > 10 ? key : std::string_view{};
#elif defined(_WIN32)
    return key.starts_with(R"(\\?\)") || key.starts_with("XInput#") ? key : std::string_view{};
#elif defined(__linux__)
    return key.starts_with("/dev/input/event") ? key : std::string_view{};
#else
    return {};
#endif
}

inline std::string controller_guid(SDL_Gamepad* pad) {
    char text[64]{};
    SDL_GUIDToString(SDL_GetJoystickGUID(SDL_GetGamepadJoystick(pad)), text, sizeof text);
    return text;
}

inline std::array<SDL_Gamepad*, 2> assign_player_pads(const std::vector<SDL_Gamepad*>& connected,
                                                    const std::array<std::string, 2>& saved_guids,
                                                    const std::array<SDL_JoystickID, 2>& selected_ids) {
    std::array<SDL_Gamepad*, 2> pads{};
    const auto assign = [&](std::size_t player, auto matches) {
        if (pads[player]) return;
        for (auto* pad : connected) {
            if (pad != pads[0] && pad != pads[1] && matches(pad)) {
                pads[player] = pad;
                return;
            }
        }
    };
    for (std::size_t player = 0; player < pads.size(); ++player)
        if (selected_ids[player])
            assign(player, [&](auto* pad) { return SDL_GetGamepadID(pad) == selected_ids[player]; });
    for (std::size_t player = 0; player < pads.size(); ++player)
        if (!saved_guids[player].empty())
            assign(player, [&](auto* pad) { return controller_guid(pad) == saved_guids[player]; });
    for (std::size_t player = 0; player < pads.size(); ++player)
        assign(player, [](auto*) { return true; });
    return pads;
}

class ControllerPairing {
public:
    enum class Claim { acquired, unsupported, busy, failed };

    Claim claim(SDL_Gamepad* pad, std::string_view key, const std::filesystem::path& lock_file) {
        if (key.empty()) return Claim::unsupported;
        if (lock_file.empty()) return Claim::failed;
        if (pad_) return Claim::busy;
        // All processes use the same empty file. The kernel holds the device
        // claim in a byte range, so no device IDs or pairings are written out.
        std::uint64_t hash = 14695981039346656037ull;
        for (unsigned char c : key) hash = (hash ^ c) * 1099511628211ull;
        std::error_code error;
        lock_.emplace(lock_file, error, 1 + (hash & 0x3fffffffffffffffull));
        if (error) {
            lock_.reset();
            return error == std::errc::device_or_resource_busy ? Claim::busy : Claim::failed;
        }
        pad_ = pad;
        return Claim::acquired;
    }

    void reset() {
        pad_ = nullptr;
        ready_ = false;
        lock_.reset();
    }

    SDL_Gamepad* paired() const { return pad_; }
    SDL_Gamepad* active() const { return ready_ && SDL_GamepadConnected(pad_) ? pad_ : nullptr; }

    // Drain the pairing press and its mapped gamepad event. Call only after
    // polling the current event batch so neither event can reach a menu.
    bool finish_press() {
        if (!pad_ || ready_ || !SDL_GamepadConnected(pad_)) return false;
        SDL_Joystick* joystick = SDL_GetGamepadJoystick(pad_);
        for (int i = 0, count = SDL_GetNumJoystickButtons(joystick); i < count; ++i)
            if (SDL_GetJoystickButton(joystick, i)) return false;
        for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i)
            if (SDL_GetGamepadButton(pad_, static_cast<SDL_GamepadButton>(i))) return false;
        ready_ = true;
        return true;
    }

private:
    SDL_Gamepad* pad_ = nullptr;
    bool ready_ = false;
    std::optional<InstanceLock> lock_;
};

// Only event types that can carry input into the window or its menu.
inline SDL_JoystickID controller_input_id(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_JOYSTICK_AXIS_MOTION: return event.jaxis.which;
    case SDL_EVENT_JOYSTICK_BALL_MOTION: return event.jball.which;
    case SDL_EVENT_JOYSTICK_HAT_MOTION: return event.jhat.which;
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
    case SDL_EVENT_JOYSTICK_BUTTON_UP: return event.jbutton.which;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: return event.gaxis.which;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: return event.gbutton.which;
    case SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN:
    case SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION:
    case SDL_EVENT_GAMEPAD_TOUCHPAD_UP: return event.gtouchpad.which;
    case SDL_EVENT_GAMEPAD_SENSOR_UPDATE: return event.gsensor.which;
    default: return 0;
    }
}

} // namespace tools
