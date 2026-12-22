#pragma once

#include <array>
#include <cstdint>
#include <utility>

namespace tools {

// Translate a shortcut into the same eight-way lever and buttons as the arcade.
// Advance once per emulated frame, before recording or sending the local inputs.
class AppealInput {
public:
    bool in_progress() const { return frame_ < kFrames; }

    uint8_t sample(uint8_t controls, uint8_t held, bool enabled, bool cancel) {
        const uint8_t pressed = held & ~std::exchange(previous_, held);
        if (cancel || !enabled) frame_ = kFrames;
        if (!enabled || cancel) return controls;

        if (frame_ == kFrames) {
            if (!pressed) return controls;
            // If several shortcuts are pressed together, only the first one fires.
            const bool thank_you = pressed & 1;
            const bool sorry = !thank_you && (pressed & 2);
            clockwise_ = !sorry;
            buttons_ = thank_you || sorry ? kBeat : kBeat | kCharge | kJump;
            frame_ = 0;
        }

        // Release a held direction/attack before sending the tested 270° motion.
        // Each position lasts two frames, with the buttons on the last two frames.
        const int frame = frame_++;
        if (frame < kNeutralFrames) return 0xFF;
        const uint8_t buttons = frame >= kFrames - 2 ? buttons_ : 0;
        if (frame == kFrames - 1) return static_cast<uint8_t>(~buttons);
        const int step = (frame - kNeutralFrames) / 2;
        const int direction = clockwise_ ? step : (8 - step) % 8;
        return static_cast<uint8_t>(~(kDirections[direction] | buttons));
    }

private:
    static constexpr uint8_t kBeat = 0x01, kCharge = 0x02, kJump = 0x08;
    static constexpr uint8_t kUp = 0x20, kDown = 0x10, kRight = 0x40, kLeft = 0x80;
    static constexpr std::array<uint8_t, 8> kDirections = {
        kUp, kUp | kRight, kRight, kRight | kDown, kDown, kDown | kLeft, kLeft, kLeft | kUp};
    static constexpr int kNeutralFrames = 2, kFrames = kNeutralFrames + 7 * 2 + 1;
    uint8_t previous_ = 0, buttons_ = 0;
    int frame_ = kFrames;
    bool clockwise_ = true;
};

} // namespace tools
