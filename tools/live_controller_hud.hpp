#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <span>

namespace tools {

struct LiveControls {
    uint8_t bits = 0xff;
    uint8_t released = 0;
};

class LiveControlHistory {
public:
    LiveControls sample(uint64_t frame, uint8_t bits) {
        if (frame <= last_frame_ || frame - last_frame_ > 1) {
            release_until_.fill(0);
            previous_ = bits;
        }
        uint8_t released = 0;
        for (unsigned button = 0; button < release_until_.size(); ++button) {
            const unsigned mask = 1u << button;
            if (!(bits & mask)) release_until_[button] = 0;
            else if (!(previous_ & mask)) release_until_[button] = frame + 6;
            if ((bits & mask) && frame < release_until_[button]) released |= mask;
        }
        last_frame_ = frame;
        previous_ = bits;
        return {bits, released};
    }

private:
    uint64_t last_frame_ = 0;
    uint8_t previous_ = 0xff;
    std::array<uint64_t, 4> release_until_{};
};

struct LiveControllerBox {
    int x, y, width, height;
};

constexpr int kLiveControllerWidth = 110, kLiveControllerHeight = 62;
constexpr int kLiveControllerBodyY = 13;

inline LiveControllerBox live_control_box(int output_width, int picture_width, int view_y,
                                          int view_height, bool left_side) {
    const int left_width = (output_width - picture_width) / 2;
    const int rail_x = left_side ? 0 : left_width + picture_width;
    const int rail_width = left_side ? left_width : output_width - rail_x;
    const int margin = std::max(6, rail_width / 20);
    const int width = std::min(rail_width - 2 * margin, view_height / 2);
    if (width <= 0) return {};
    const int height = width * kLiveControllerHeight / kLiveControllerWidth;
    return {rail_x + (rail_width - width) / 2, view_y + (view_height - height) / 2, width, height};
}

// Draw at output resolution, in the side rail next to the corresponding player's view.
inline void draw_live_controls(std::span<uint32_t> pixels, int stride, LiveControllerBox box,
                               std::size_t seat, LiveControls controls) {
    if (box.width <= 0 || box.height <= 0) return;
    const auto put = [&](int x, int y, uint32_t rgb, unsigned alpha = 255) {
        const int left = box.x + x * box.width / kLiveControllerWidth;
        const int right = box.x + (x + 1) * box.width / kLiveControllerWidth;
        const int top = box.y + y * box.height / kLiveControllerHeight;
        const int bottom = box.y + (y + 1) * box.height / kLiveControllerHeight;
        for (int row = top; row < bottom; ++row)
            for (int col = left; col < right; ++col) {
                auto& dest = pixels[row * stride + col];
                if (alpha == 255) {
                    dest = 0xff000000 | rgb;
                    continue;
                }
                uint32_t mixed = 0xff000000;
                for (unsigned shift : {0u, 8u, 16u}) {
                    const unsigned src = (rgb >> shift) & 255;
                    const unsigned bg = (dest >> shift) & 255;
                    mixed |= ((src * alpha + bg * (255 - alpha) + 127) / 255) << shift;
                }
                dest = mixed;
            }
    };
    const auto letter = [&](int left, int top, const std::array<uint8_t, 7>& glyph, uint32_t colour) {
        for (int y = 0; y < 7; ++y)
            for (int x = 0; x < 5; ++x)
                if (glyph[y] & (16 >> x)) put(left + x, top + y, colour);
    };
    const auto disk = [&](int cx, int cy, int radius, uint32_t rgb, unsigned alpha = 255) {
        for (int y = -radius; y <= radius; ++y)
            for (int x = -radius; x <= radius; ++x)
                if (x * x + y * y <= radius * radius) put(cx + x, cy + y, rgb, alpha);
    };
    for (int y = 0; y < kLiveControllerHeight; ++y)
        for (int x = 0; x < kLiveControllerWidth; ++x) {
            const int edge_x = std::min(x, kLiveControllerWidth - 1 - x);
            const int edge_y = std::min(y, kLiveControllerHeight - 1 - y);
            if (edge_x + edge_y < 4) continue;
            const bool border = std::min(edge_x, edge_y) == 0 || edge_x + edge_y == 4;
            put(x, y, border ? 0x77768a : 0x17151f);
        }
    constexpr std::array<uint8_t, 7> numbers[] = {
        {4, 12, 4, 4, 4, 4, 14}, {14, 17, 1, 2, 4, 8, 31},
        {30, 1, 1, 14, 1, 1, 30}, {2, 6, 10, 18, 31, 2, 2},
    };
    if (seat < std::size(numbers)) {
        letter(49, 5, numbers[seat], 0xf6f3ff);
        letter(55, 5, {30, 17, 17, 30, 16, 16, 16}, 0xf6f3ff);
    }
    for (int x = 8; x < kLiveControllerWidth - 8; ++x) put(x, 15, 0x39364a);

    constexpr int cx = 26, cy = 24 + kLiveControllerBodyY;
    const int sx = int(!(controls.bits & 0x40)) - int(!(controls.bits & 0x80));
    const int sy = int(!(controls.bits & 0x10)) - int(!(controls.bits & 0x20));
    for (int y = -16; y <= 16; ++y)
        for (int x = -16; x <= 16; ++x) {
            const int sum = std::abs(x) + std::abs(y);
            if (sum > 23) continue;
            const bool edge = sum == 23 || std::max(std::abs(x), std::abs(y)) == 16;
            put(cx + x, cy + y, edge ? 0x777286 : 0x25222f);
        }
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            if (!x && !y) continue;
            const int reach = x && y ? 14 : 20;
            disk(cx + x * reach, cy + y * reach, 1, x == sx && y == sy ? 0xe1b4ff : 0x767487);
        }
    for (int step = 0; step <= 7; ++step) disk(cx + sx * step, cy + sy * step, 1, 0xb4a8bf);
    const int reach = sx && sy ? 8 : 10;
    const int ball_x = cx + sx * reach, ball_y = cy + sy * reach;
    disk(ball_x, ball_y, 8, 0x240a43);
    disk(ball_x, ball_y - 1, 7, 0x8435d9);
    disk(ball_x - 2, ball_y - 3, 3, 0xbc70ff);
    put(ball_x - 3, ball_y - 4, 0xf4d7ff);

    struct Button {
        int x, y, bit;
        uint32_t colour;
        std::array<uint8_t, 7> glyph;
    };
    constexpr Button buttons[] = {
        {64, 13, 0, 0xffaa26, {30, 17, 17, 30, 17, 17, 30}}, // Beat
        {91, 13, 1, 0xff555c, {14, 17, 16, 16, 16, 17, 14}}, // Charge
        {64, 35, 2, 0xc782ff, {15, 16, 16, 14, 1, 1, 30}},   // Shift
        {91, 35, 3, 0xffdc37, {7, 2, 2, 2, 2, 18, 12}},      // Jump
    };
    for (const auto& b : buttons) {
        const int y = b.y + kLiveControllerBodyY;
        const bool held = !(controls.bits & (1u << b.bit));
        const bool glow = controls.released & (1u << b.bit);
        if (held || glow) {
            disk(b.x, y, 11, b.colour, held ? 255 : 130);
            disk(b.x, y, 9, held ? 0xfff3e9 : b.colour, held ? 255 : 180);
        } else {
            disk(b.x, y, 9, 0x101018);
        }
        disk(b.x, y, 7, b.colour, held ? 255 : 185);
        letter(b.x - 2, y - 3, b.glyph, 0x1b1221);
    }
}

} // namespace tools
