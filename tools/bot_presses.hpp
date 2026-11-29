// A test player pressing all the time, as real players do: the window's SPIKEOUT_TEST_BOT=SEED[@FROM] (tests: the
// owner's hand tests, a window played by a bot). gamerun --bot is the same kind (its own copy, kept as it was: its
// draws' order is the compiler's, so moving it here would change its test games). Random moves held 10-44 frames, beats, jumps, charges,
// shifts; coin and start every 3,000 frames, so it plays on after a game over; from FROM (default 1,200) for 150,000
// frames (43 minutes).
#pragma once

#include <cstdint>
#include <random>
#include <vector>

namespace tools {

struct BotPress {
    const char* name; // (coin, start, up, down, left, right, beat, jump, charge, shift)
    uint64_t frame, frames;
};

inline std::vector<BotPress> bot_presses(uint32_t seed, int board, uint64_t from = 1200) {
    std::vector<BotPress> out;
    std::mt19937 r(seed * 4u + static_cast<uint32_t>(board));
    auto n = [&](uint32_t k) { return static_cast<uint64_t>(r() % k); };
    static const char* const dirs[] = {"up", "down", "left", "right"};
    for (uint64_t f = from; f < from + 150000;) {
        if (f % 3000 < 30) {
            out.push_back({"coin", f, 6}), out.push_back({"start", f + 60, 6});
            f += 120;
            continue;
        }
        switch (n(10)) {
        case 0: case 1: case 2: case 3: out.push_back({dirs[n(4)], f, 10 + n(35)}); f += 8 + n(20); break;
        case 4: case 5: case 6: out.push_back({"beat", f, 2 + n(5)}); f += 10 + n(15); break;
        case 7: out.push_back({"jump", f, 3 + n(4)}); f += 20 + n(20); break;
        case 8: out.push_back({"charge", f, 20 + n(30)}); f += 40 + n(20); break;
        default: out.push_back({"shift", f, 4}); f += 15 + n(15); break;
        }
    }
    return out;
}

} // namespace tools
