#pragma once

#include <algorithm>
#include <cstdint>

namespace m3::games {

// The arcade's clockwise 270-degree lever motion followed by Beat. Read
// settled cabinet inputs, so keyboard shortcuts, controllers and replays agree.
struct MikhailAppeal {
    uint8_t direction = 8, clockwise = 0, age = 0;
    bool pending = false, entered = false, spoken = false;
    uint8_t pending_age = 0;
    uint32_t hit_targets = 0;

    bool sample(uint8_t controls, uint8_t elapsed, bool beat_pressed) {
        age = static_cast<uint8_t>(std::min(255, int(age) + elapsed));
        if (age > 36) direction = 8, clockwise = 0;
        uint8_t next = 8;
        switch (controls & 0xF0) {
        case 0x20: next = 0; break;
        case 0x60: next = 1; break;
        case 0x40: next = 2; break;
        case 0x50: next = 3; break;
        case 0x10: next = 4; break;
        case 0x90: next = 5; break;
        case 0x80: next = 6; break;
        case 0xA0: next = 7; break;
        default: break;
        }
        if (next < 8 && next != direction) {
            if (direction == 8) clockwise = 0, age = 0;
            else {
                const int delta = (next + 8 - direction) % 8;
                if (delta == 1 || delta == 2) clockwise = static_cast<uint8_t>(std::min(8, clockwise + delta));
                else clockwise = 0, age = 0;
            }
            direction = next;
        }
        const bool thank_you = beat_pressed && (controls & 0x0F) == 1 && clockwise >= 6 && age <= 36;
        if (beat_pressed) direction = 8, clockwise = age = 0;
        return thank_you;
    }
};

inline constexpr uint16_t kMikhailThankYou = 0x08C2;
inline constexpr uint16_t kMikhailThankYouEnd = 300;
// Original-speed minimp3 PCM: the last sample above -40 dB is 84602/44100 s.
// At the hardware refresh of 57.524160 Hz, frame 191 puts that tail within
// one frame of the 300-frame motion's sword recovery (without resampling).
inline constexpr uint16_t kMikhailThankYouVoiceFrame = 191;

} // namespace m3::games
