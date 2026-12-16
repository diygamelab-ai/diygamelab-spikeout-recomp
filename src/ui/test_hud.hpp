#pragma once

#include <cstdint>
#include <string>

namespace ui {

inline constexpr int kBroadcastBrandFooterAt720 = 43;
inline constexpr int kBroadcastNameHeaderAt720 = 32;

struct HudPlayer {
    std::string name;
    bool speaking = false;
    bool voice_visible = false, voice_armed = false;
    bool local = false;
    std::string voice_status; // local voice authorization/status, below the microphone
    bool operator==(const HudPlayer&) const = default;
};

struct HudViewport {
    int x = 0, y = 0, width = 0, height = 0;
    HudPlayer player;
    int seat = -1; // Broadcast viewport, with its own seat label.
    int name_x = 0, name_width = 0, name_y = -1; // Optional broadcast name, in output pixels.
};

struct HudPixel {
    uint32_t index, argb; // premultiplied, in the final broadcast frame
};

} // namespace ui
