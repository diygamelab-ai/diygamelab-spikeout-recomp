#include "test.hpp"

#include "games/mikhail_appeal.hpp"

#include "../tools/appeal_input.hpp"

#include <array>
#include <cstdint>

namespace {

constexpr uint8_t kNeutral = 0xFF;
constexpr uint8_t kThankYou = 1, kSorry = 2, kSPTaunt = 4;

TEST_CASE("appeal_shortcuts_emit_the_arcade_sequence_once_per_press") {
    constexpr std::array<uint8_t, 17> clockwise = {
        0xFF, 0xFF, 0xDF, 0xDF, 0x9F, 0x9F, 0xBF, 0xBF, 0xAF,
        0xAF, 0xEF, 0xEF, 0x6F, 0x6F, 0x7F, 0x7E, 0xFE};
    constexpr std::array<uint8_t, 17> counterclockwise = {
        0xFF, 0xFF, 0xDF, 0xDF, 0x5F, 0x5F, 0x7F, 0x7F, 0x6F,
        0x6F, 0xEF, 0xEF, 0xAF, 0xAF, 0xBF, 0xBE, 0xFE};
    auto special = clockwise;
    special[15] = 0x74;
    special[16] = 0xF4;

    const auto check = [](uint8_t held, const auto& sequence) {
        tools::AppealInput input;
        for (uint8_t expected : sequence)
            CHECK_EQ(input.sample(0xBF, held, true, false), expected);
        CHECK_EQ(input.sample(0xBF, held, true, false), uint8_t{0xBF});
        CHECK_EQ(input.sample(0xBF, 0, true, false), uint8_t{0xBF});
        CHECK_EQ(input.sample(0xBF, held, true, false), kNeutral);
    };
    check(kThankYou, clockwise);
    check(kSorry, counterclockwise);
    check(kSPTaunt, special);
    check(kThankYou | kSorry | kSPTaunt, clockwise);
}

TEST_CASE("appeal_shortcuts_cancel_and_require_a_fresh_press_after_disabling") {
    tools::AppealInput input;
    constexpr uint8_t ordinary = 0xEF;
    CHECK_EQ(input.sample(ordinary, kSPTaunt, true, false), kNeutral);
    CHECK_EQ(input.sample(ordinary, kSPTaunt, true, false), kNeutral);
    CHECK_EQ(input.sample(ordinary, kSPTaunt, true, true), ordinary);
    CHECK_EQ(input.sample(ordinary, kSPTaunt, true, false), ordinary);

    CHECK_EQ(input.sample(ordinary, 0, false, false), ordinary);
    CHECK_EQ(input.sample(ordinary, kSorry, false, false), ordinary);
    CHECK_EQ(input.sample(ordinary, kSorry, true, false), ordinary);
    CHECK_EQ(input.sample(ordinary, 0, true, false), ordinary);
    CHECK_EQ(input.sample(ordinary, kSorry, true, false), kNeutral);
}

} // namespace


TEST_CASE("Mikhail thank you recognizes settled shortcut inputs but not Sorry or Special") {
    for (uint8_t shortcut : {uint8_t{1}, uint8_t{2}, uint8_t{4}}) {
        tools::AppealInput input;
        m3::games::MikhailAppeal appeal;
        uint8_t previous = 0;
        int fired = 0;
        for (int frame = 0; frame < 60; ++frame) {
            const uint8_t controls = static_cast<uint8_t>(~input.sample(0xFF, shortcut, true, false));
            fired += appeal.sample(controls, 1, (controls & 1) && !(previous & 1));
            previous = controls;
        }
        CHECK_EQ(fired, shortcut == 1 ? 1 : 0);
    }
}

TEST_CASE("Mikhail manual lever motion accepts skipped diagonals and rejects expired turns") {
    m3::games::MikhailAppeal manual;
    for (uint8_t control : {0x20, 0x40, 0x10}) CHECK(!manual.sample(control, 3, false));
    CHECK(manual.sample(0x81, 3, true));
    CHECK(!manual.sample(1, 1, true));
    m3::games::MikhailAppeal expired;
    for (uint8_t control : {0x20, 0x60, 0x40, 0x50, 0x10, 0x90}) expired.sample(control, 2, false);
    CHECK(!expired.sample(0x81, 40, true));
}
