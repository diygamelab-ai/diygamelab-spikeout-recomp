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
    constexpr tools::LiveControllerBox box{22, 20, tools::kLiveControllerWidth, tools::kLiveControllerHeight};
    constexpr int left = box.x, top = box.y + tools::kLiveControllerBodyY;
    constexpr uint32_t background = 0xff334455;
    std::vector<uint32_t> pixels(stride * height);
    for (auto direction : directions) {
        std::fill(pixels.begin(), pixels.end(), background);
        tools::draw_live_controls(pixels, stride, box, 0, {static_cast<uint8_t>(~direction.mask), 0});
        CHECK_EQ(pixels[(top + 24 + direction.y) * stride + left + 26 + direction.x], 0xffe1b4ff);
        CHECK_EQ(pixels[(top + 24 - direction.y) * stride + left + 26 - direction.x], 0xff767487);
        CHECK_EQ(pixels[top * stride + left - 1], background);
        CHECK_EQ(pixels[(box.y + box.height) * stride + left], background);
    }

    constexpr int button_x[] = {65, 90, 55, 115};
    constexpr int button_y[] = {13, 13, 35, 13};
    for (unsigned held = 0; held < 4; ++held) {
        std::fill(pixels.begin(), pixels.end(), background);
        tools::draw_live_controls(pixels, stride, box, held, {static_cast<uint8_t>(~(1u << held)), 0});
        for (unsigned button = 0; button < 4; ++button)
            CHECK_EQ(pixels[(top + button_y[button]) * stride + left + button_x[button] + 8],
                     button == held ? 0xfffff3e9 : 0xff101018);
    }
    for (const auto& size : {std::array{1280, 720, 930}, std::array{1920, 1080, 1396},
                             std::array{2560, 1440, 1860}, std::array{3840, 2160, 2792}}) {
        const auto [width, height, picture_width] = size;
        const int screen_left = (width - picture_width) / 2;
        for (int views = 1; views <= 4; ++views) {
            for (int tile = 0; tile < views; ++tile) {
                const int view_height = views == 1 ? height : views == 2 ? (width / 2) * 384 / 496 : height / 2;
                const int view_width = views == 1 ? picture_width : views == 2 ? width / 2 : picture_width / 2;
                const int view_x = (views == 2 ? 0 : screen_left) + (tile % 2) * view_width;
                const int view_y = views == 2 ? (height - view_height) / 2 : tile / 2 * view_height;
                const auto panel = tools::live_control_box(view_x, view_y, view_width, view_height, true);
                CHECK(panel.width > tools::kLiveControllerWidth);
                CHECK(panel.x >= view_x && panel.x + panel.width < view_x + view_width);
                CHECK(panel.y >= view_y && panel.y + panel.height < view_y + view_height);
                CHECK_EQ(panel.y + panel.height, view_y + view_height * 98 / 100);
                CHECK(std::abs(2 * panel.x + panel.width - (2 * view_x + view_width)) <= 1);
            }
        }
    }
    return test::failures() == 0 ? 0 : 1;
}
