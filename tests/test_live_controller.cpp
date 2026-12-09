#include "test.hpp"
#include "live_controller_hud.hpp"

#include <vector>

int main() {
    tools::LiveControlHistory history;
    CHECK_EQ(history.sample(1, 0xff).released, 0);
    CHECK_EQ(history.sample(2, 0xfe).bits, 0xfe);
    CHECK_EQ(history.sample(3, 0xff).released, 1);
    for (unsigned frame = 4; frame < 9; ++frame) CHECK_EQ(history.sample(frame, 0xff).released, 1);
    CHECK_EQ(history.sample(9, 0xff).released, 0);
    CHECK_EQ(history.sample(10, 0xfd).released, 0);
    CHECK_EQ(history.sample(11, 0xff).released, 2);
    CHECK_EQ(history.sample(8, 0xff).released, 0); // rewind
    CHECK_EQ(history.sample(9, 0xf7).bits, 0xf7);
    CHECK_EQ(history.sample(20, 0xff).released, 0); // skip across a discontinuity

    struct Direction { uint8_t mask; int x, y; };
    constexpr Direction directions[] = {
        {0x20, 0, -20}, {0x60, 14, -14}, {0x40, 20, 0}, {0x50, 14, 14},
        {0x10, 0, 20}, {0x90, -14, 14}, {0x80, -20, 0}, {0xa0, -14, -14},
    };
    constexpr int stride = 400, height = 250;
    constexpr int view_x = 125, view_y = 21, view_w = 200, view_h = 180;
    constexpr int left = view_x + view_w - 116, top = view_y + view_h * 59 / 100 - 55;
    constexpr uint32_t background = 0xff334455;
    std::vector<uint32_t> pixels(stride * height);
    for (auto direction : directions) {
        std::fill(pixels.begin(), pixels.end(), background);
        tools::draw_live_controls(pixels, stride, view_x, view_y, view_w, view_h,
                                  {static_cast<uint8_t>(~direction.mask), 0});
        CHECK_EQ(pixels[(top + 24 + direction.y) * stride + left + 26 + direction.x], 0xffe1b4ff);
        CHECK_EQ(pixels[(top + 24 - direction.y) * stride + left + 26 - direction.x], 0xff767487);
        CHECK_EQ(pixels[top * stride + left - 1], background);
        CHECK_EQ(pixels[(view_y + view_h) * stride + left], background);
    }

    constexpr int button_x[] = {64, 91, 64, 91};
    constexpr int button_y[] = {13, 13, 35, 35};
    for (unsigned held = 0; held < 4; ++held) {
        std::fill(pixels.begin(), pixels.end(), background);
        tools::draw_live_controls(pixels, stride, view_x, view_y, view_w, view_h,
                                  {static_cast<uint8_t>(~(1u << held)), 0});
        for (unsigned button = 0; button < 4; ++button)
            CHECK_EQ(pixels[(top + button_y[button]) * stride + left + button_x[button] + 8],
                     button == held ? 0xfffff3e9 : 0xff101018);
    }
    return test::failures() == 0 ? 0 : 1;
}
