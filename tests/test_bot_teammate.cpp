#include "../tools/bot_teammate.hpp"
#include "test.hpp"

#include <bit>
#include <map>

namespace {

using namespace tools::spikebot;

class Stairway : public View {
public:
    Stairway() {
        word(r13() - 7832, 0x2000);
        word(0x2000, 0x2100);
        word(0x2008, 0xFFFFFFFF);
        word(0x200C, 0x2200);
        real(0x2210, 9.0f);
        real(0x2214, 1.0f);
        word(0x2218, 9);
        real(0x7F768, 1.0f);
        real(0x7F770, 1.0f);
        words_[0x2400] = 0xFFFF;
        words_[0x10400A] = 0x0700; // in play
        for (uint32_t step = 0; step < 9; ++step) {
            const uint32_t plane = 0x3000 + 64 * step;
            word(0x2100 + 4 * step, plane);
            word(plane, 1);
            real(plane + 4, static_cast<float>(step) / 2);
            real(plane + 12, 1.0f);
            word(plane + 20, 0x2400);
            word(plane + 24, 0xFFFFFFFF);
        }
    }

    uint32_t r13() const override { return 0x101000; }
    std::size_t player() const override { return 1; }
    uint16_t read16(uint32_t addr) const override {
        const auto it = words_.find(addr);
        return it == words_.end() ? 0 : it->second;
    }

    void place(std::size_t seat, float x, float y, uint16_t flags, uint16_t health = 100) {
        const uint32_t base = ram::kPlayer + static_cast<uint32_t>(seat) * ram::kSlot;
        words_[base + ram::kLive] = static_cast<uint16_t>(flags << 8);
        words_[base + ram::kHealth] = health;
        real(base + ram::kX, x);
        real(base + ram::kY, y);
        real(base + ram::kZ, 0.5f);
    }

private:
    void word(uint32_t addr, uint32_t value) {
        words_[addr] = static_cast<uint16_t>(value >> 16);
        words_[addr + 2] = static_cast<uint16_t>(value);
    }

    void real(uint32_t addr, float value) { word(addr, std::bit_cast<uint32_t>(value)); }

    std::map<uint32_t, uint16_t> words_;
};

} // namespace

TEST_CASE("bot follows a player up and down stairs while the game sets flag 0x40") {
    for (bool up : {true, false}) {
        Stairway view;
        // These flags were recorded in Diesel Town while the player was moving.
        view.place(0, up ? 8.5f : 0.5f, up ? 4.0f : 0.0f, 0x43);
        view.place(1, up ? 0.5f : 8.5f, up ? 0.0f : 4.0f, 0x41);
        Teammate bot;
        const auto follow = bot.sample(view, 0, 100, message(Order::follow), true);
        CHECK_EQ(follow.bank0, 0xFF);
        CHECK((follow.controls & 0xF0) != 0xF0);
        CHECK_EQ((follow.controls & (1 << Jump)) == 0, up);

        view.place(0, 8.5f, 4.0f, 0x43, 0);
        const auto idle = bot.sample(view, 0, 124, message(Order::follow), true);
        CHECK_EQ(idle.controls, 0xFF);
    }
}
