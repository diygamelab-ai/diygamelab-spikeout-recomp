// The input delay's Auto (tools::DelayTuner::step): fed made-up seconds of hitches, what it decides. With rollback it
// tries a frame more when hitches are frequent and keeps it only if they come down; tries a frame less once calm.
#include "../tools/delay_tuner.hpp"
#include "test.hpp"

#include <cstdint>
#include <functional>

namespace {

// `seconds` of play: each second's hitches from `hitches(delay)`; the delay as the tuner moves it.
uint64_t play(tools::DelayTuner& t, int one_way, uint64_t& delay, int seconds, const std::function<uint64_t(uint64_t)>& hitches) {
    uint64_t moves = 0;
    for (int s = 0; s < seconds; ++s) {
        const uint64_t next = t.step(one_way, true, hitches(delay), delay);
        moves += next != delay;
        delay = next;
    }
    return moves;
}

} // namespace

TEST_CASE("auto delay: a close player with frequent hitches gets a frame when it halves them") {
    tools::DelayTuner t;
    uint64_t delay = tools::DelayTuner::base(5, true);
    CHECK_EQ(delay, uint64_t{0}); // (5 ms one way: the distance asks for none)
    play(t, 5, delay, 30, [](uint64_t d) { return d == 0 ? uint64_t{3} : uint64_t{1}; });
    CHECK_EQ(delay, uint64_t{1});
}

TEST_CASE("auto delay: a frame that doesn't help is given back, and not tried again at once") {
    tools::DelayTuner t;
    uint64_t delay = 0;
    const uint64_t moves = play(t, 5, delay, 25, [](uint64_t) { return uint64_t{3}; });
    CHECK_EQ(delay, uint64_t{0});
    CHECK_EQ(moves, uint64_t{2}); // (up once, back once: then resting)
}

TEST_CASE("auto delay: calm for long, a frame less tried, and kept when still calm") {
    tools::DelayTuner t;
    uint64_t delay = 0;
    play(t, 5, delay, 20, [](uint64_t d) { return d == 0 ? uint64_t{3} : uint64_t{0}; });
    CHECK_EQ(delay, uint64_t{1});
    // (the hitches gone at either delay now: the other player's line got better)
    play(t, 5, delay, 60, [](uint64_t) { return uint64_t{0}; });
    CHECK_EQ(delay, uint64_t{0});
}

TEST_CASE("auto delay: a frame less that brings the hitches back goes back up, and stays a while") {
    tools::DelayTuner t;
    uint64_t delay = 0;
    play(t, 5, delay, 20, [](uint64_t d) { return d == 0 ? uint64_t{3} : uint64_t{0}; });
    CHECK_EQ(delay, uint64_t{1});
    play(t, 5, delay, 50, [](uint64_t d) { return d == 0 ? uint64_t{3} : uint64_t{0}; });
    CHECK_EQ(delay, uint64_t{1});
    const uint64_t moves = play(t, 5, delay, 90, [](uint64_t d) { return d == 0 ? uint64_t{3} : uint64_t{0}; });
    CHECK_EQ(delay, uint64_t{1});
    CHECK_EQ(moves, uint64_t{0}); // (no lower again for 2 minutes)
}

TEST_CASE("auto delay: no rollback, the distance's frames, after 3 seconds asking") {
    tools::DelayTuner t;
    uint64_t delay = 0;
    for (int s = 0; s < 2; ++s) delay = t.step(60, false, 0, delay);
    CHECK_EQ(delay, uint64_t{0});
    delay = t.step(60, false, 0, delay);
    CHECK_EQ(delay, uint64_t{1});
    for (int s = 0; s < 20; ++s) delay = t.step(60, false, 0, delay);
    CHECK_EQ(delay, tools::DelayTuner::most(60));
}

TEST_CASE("auto delay: never past the distance's frames plus two") {
    tools::DelayTuner t;
    uint64_t delay = 0;
    play(t, 5, delay, 400, [](uint64_t d) { return uint64_t{8} >> d; }); // (each frame halves them)
    CHECK_EQ(delay, uint64_t{2});
}

// Frame skip (tools::FrameSkip, docs/slow-players.md step 6): fed made-up frames' timings, what it skips.
#include "../tools/frame_skip.hpp"

TEST_CASE("frame skip: off while this PC keeps up, a single slow frame or two included") {
    tools::FrameSkip s;
    for (int f = 0; f < 600; ++f) s.frame_end(f % 100 == 0 ? 25.0 : 9.0, 3.0, s.skip_next()); // (a hiccup now and then)
    CHECK(!s.on());
    CHECK_EQ(s.skipped(), uint64_t{0});
}

TEST_CASE("frame skip: a one-off frame (a room set up, a state saved) doesn't turn it on") {
    tools::FrameSkip s;
    for (int f = 0; f < 600; ++f) s.frame_end(f == 300 || f == 450 ? 600.0 : 4.0, 2.0, s.skip_next()); // (the owner's room: ~4 ms a frame)
    CHECK(!s.on());
    CHECK_EQ(s.skipped(), uint64_t{0});
    CHECK_EQ(s.spikes(), uint64_t{2});
}

TEST_CASE("frame skip: work over a frame turns it on, every other frame skipped, never two in a row") {
    tools::FrameSkip s;
    bool last = false;
    for (int f = 0; f < 300; ++f) { // (drawn frames 22 ms, 10 of it drawing: over the 17.4 a frame has; skipped 12)
        const bool skip = s.skip_next();
        CHECK(!(skip && last));
        s.frame_end(skip ? 12.0 : 22.0, skip ? 0.0 : 10.0, skip);
        last = skip;
    }
    CHECK(s.on());
    CHECK(s.skipped() > 100);
    CHECK_EQ(s.no_help(), uint64_t{0});
}

TEST_CASE("frame skip: off again once its work is well under a frame for a while") {
    tools::FrameSkip s;
    for (int f = 0; f < 200; ++f) {
        const bool skip = s.skip_next();
        s.frame_end(skip ? 14.0 : 22.0, skip ? 0.0 : 8.0, skip);
    }
    CHECK(s.on());
    int frames = 0;
    while (s.on() && frames < 2000) s.frame_end(10.0, 4.0, s.skip_next()), ++frames;
    CHECK(!s.on());
    CHECK(frames > static_cast<int>(tools::FrameSkip::kCalmFrames)); // (counted on drawn frames, after the average came down)
}

TEST_CASE("frame skip: off again when leaving drawing out saves nothing, and not tried again for a while") {
    // (the time elsewhere: every frame 20 ms, drawn or not, 3 of it drawing; the room's start, four boards each
    // spinning in the game's network test, 2026-11-28)
    tools::FrameSkip s;
    int on_at = -1, off_at = -1, again_at = -1;
    for (int f = 0; f < 3000; ++f) {
        const bool skip = s.skip_next();
        const auto change = s.frame_end(20.0, skip ? 0.0 : 3.0, skip);
        if (change == tools::FrameSkip::Change::on) (on_at < 0 ? on_at : again_at) = f;
        if (change == tools::FrameSkip::Change::off_no_help && off_at < 0) off_at = f;
    }
    CHECK(on_at >= 0);
    CHECK(off_at >= 0);
    CHECK_EQ(off_at - on_at, static_cast<int>(tools::FrameSkip::kJudged));
    CHECK(again_at - off_at >= static_cast<int>(tools::FrameSkip::kBackOff)); // (backed off, then tried again)
    CHECK(s.no_help() >= 2);
    CHECK(s.skipped() < 200); // (a few judgings' worth, not every other frame of the run)
}

TEST_CASE("frame skip: off at its judging when the slowness has passed already") {
    tools::FrameSkip s;
    int on_at = -1, off_at = -1;
    for (int f = 0; f < 400; ++f) { // (40 frames of 22 ms, then 6)
        const bool skip = s.skip_next();
        const auto change = s.frame_end(f < 40 ? 22.0 : 6.0, skip ? 0.0 : 3.0, skip);
        if (change == tools::FrameSkip::Change::on) on_at = f;
        if (change == tools::FrameSkip::Change::off) off_at = f;
    }
    CHECK(on_at >= 0);
    CHECK_EQ(off_at - on_at, static_cast<int>(tools::FrameSkip::kJudged));
    CHECK(!s.on());
}
TEST_CASE("frame skip: kept on when leaving drawing out does save its time") {
    // (the drawing on this PC's own path: a skipped frame 6 ms shorter)
    tools::FrameSkip s;
    for (int f = 0; f < 1000; ++f) {
        const bool skip = s.skip_next();
        s.frame_end(skip ? 14.0 : 20.0, skip ? 0.0 : 6.0, skip);
    }
    CHECK(s.on());
    CHECK_EQ(s.no_help(), uint64_t{0});
    CHECK(s.skipped() > 400);
}
TEST_CASE("frame skip: a PC a little faster since it came on: off at its trial, and it stays off") {
    // (drawn frames 22 ms, then 16: under a frame's 17.4, every frame drawn keeps up, but never under kOff's 14.8, so
    // without a trial it stayed on for good)
    tools::FrameSkip s;
    int on_at = -1, trial_at = -1, kept_at = -1;
    for (int f = 0; f < 3000; ++f) {
        const bool skip = s.skip_next();
        const bool slow = f < 300;
        const auto change = s.frame_end(skip ? 10.0 : slow ? 22.0 : 16.0, skip ? 0.0 : 6.0, skip);
        if (change == tools::FrameSkip::Change::on && on_at < 0) on_at = f;
        if (change == tools::FrameSkip::Change::trial && trial_at < 0) trial_at = f;
        if (change == tools::FrameSkip::Change::kept_off && kept_at < 0) kept_at = f;
    }
    CHECK(on_at >= 0);
    CHECK_EQ(trial_at - on_at, static_cast<int>(tools::FrameSkip::kTry));
    CHECK(kept_at > trial_at);
    CHECK_EQ(kept_at - trial_at, static_cast<int>(tools::FrameSkip::kTrialFrames)); // (its drawn frames: every one after it)
    CHECK(!s.on());
}
TEST_CASE("frame skip: still too slow at its trial: on again at once, the next trial twice as far off") {
    tools::FrameSkip s;
    std::vector<int> ons, trials;
    for (int f = 0; f < 6000; ++f) {
        const bool skip = s.skip_next();
        const auto change = s.frame_end(skip ? 12.0 : 22.0, skip ? 0.0 : 10.0, skip);
        if (change == tools::FrameSkip::Change::on) ons.push_back(f);
        if (change == tools::FrameSkip::Change::trial) trials.push_back(f);
        CHECK(change != tools::FrameSkip::Change::kept_off);
    }
    CHECK(ons.size() >= 3);
    CHECK(trials.size() >= 2);
    if (ons.size() < 3 || trials.size() < 2) return;
    CHECK_EQ(trials[0] - ons[0], static_cast<int>(tools::FrameSkip::kTry));
    CHECK(ons[1] - trials[0] <= static_cast<int>(tools::FrameSkip::kAverage)); // (back on after its average's frames)
    CHECK_EQ(trials[1] - ons[1], static_cast<int>(2 * tools::FrameSkip::kTry));
    CHECK(s.skipped() > 2500);
}
// The room timing plan (tools::RoomTiming, docs/room-timing.md): made-up rooms, the plan each gets.
#include "../tools/room_timing.hpp"

namespace {
// Seats 0-2 near each other (`near` frames one way), seat 3 `far` from each of them; every machine's rollback room `room`
// (the far one's `far_room`).
tools::RoomTiming::Room three_and_one(double near, double far, int room, int far_room) {
    tools::RoomTiming::Room r;
    r.seats = 4;
    for (std::size_t i = 0; i < 4; ++i) {
        r.in[i] = true, r.room[i] = i == 3 ? far_room : room;
        for (std::size_t j = 0; j < 4; ++j) r.t[i][j] = i == j ? 0 : i == 3 || j == 3 ? far : near;
    }
    return r;
}
} // namespace

TEST_CASE("room timing: near players alone, nobody delayed, nobody moved") {
    const auto r = three_and_one(0.5, 0.5, 8, 8);
    const auto p = tools::RoomTiming::solve(r);
    CHECK(p.ok());
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK_EQ(p.delay[i], 0);
        CHECK_EQ(p.offset[i], 0);
    }
}

TEST_CASE("room timing: a far player able to guess its whole round trip runs ahead, no delay; the near ones see it on time") {
    const auto r = three_and_one(0.5, 6, 8, 12); // (~9 ms between the near ones, ~105 ms to the far one: 12 frames there and back)
    const auto p = tools::RoomTiming::solve(r);
    CHECK(p.ok());
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK_EQ(p.delay[i], 0);
        CHECK_EQ(p.offset[i], p.offset[0]);
    }
    CHECK_EQ(p.delay[3], 0);
    CHECK_EQ(p.offset[3] - p.offset[0], 6);
    for (std::size_t j = 0; j < 3; ++j) CHECK(tools::RoomTiming::late(r, p, 3, j) <= 0); // (its buttons on time for them)
}

TEST_CASE("room timing: a far player guessing 8 of its 12 frames takes the other 4 as its own delay") {
    const auto r = three_and_one(0.5, 6, 8, 8);
    const auto p = tools::RoomTiming::solve(r);
    CHECK(p.ok());
    for (std::size_t i = 0; i < 3; ++i) CHECK_EQ(p.delay[i], 0);
    CHECK_EQ(p.offset[3] - p.offset[0], 2);
    CHECK_EQ(p.delay[3], 4);
    for (std::size_t j = 0; j < 3; ++j) {
        CHECK(tools::RoomTiming::late(r, p, 3, j) <= 0);
        CHECK(tools::RoomTiming::late(r, p, j, 3) <= 8);
    }
}

TEST_CASE("room timing: a far player whose PC can guess little takes the delay itself") {
    const auto r = three_and_one(0.5, 6, 8, 3);
    const auto p = tools::RoomTiming::solve(r);
    CHECK(p.ok());
    for (std::size_t i = 0; i < 3; ++i) CHECK_EQ(p.delay[i], 0);
    CHECK_EQ(p.offset[3] - p.offset[0], -3);
    CHECK_EQ(p.delay[3], 9);
    for (std::size_t j = 0; j < 3; ++j) {
        CHECK(tools::RoomTiming::late(r, p, 3, j) <= 0);
        CHECK(tools::RoomTiming::late(r, p, j, 3) <= 3);
    }
}

TEST_CASE("room timing: no rollback anywhere, every input on time") {
    auto r = three_and_one(0.5, 3, 0, 0);
    const auto p = tools::RoomTiming::solve(r);
    CHECK(p.ok());
    for (std::size_t i = 0; i < 4; ++i)
        for (std::size_t j = 0; j < 4; ++j)
            if (i != j) CHECK(tools::RoomTiming::late(r, p, i, j) <= 0);
    for (std::size_t i = 0; i < 3; ++i) CHECK_EQ(p.delay[i], 1); // (half a frame away: a frame each)
}

TEST_CASE("room timing: an empty seat takes no part") {
    auto r = three_and_one(0.5, 6, 8, 8);
    r.in[3] = false;
    const auto p = tools::RoomTiming::solve(r);
    CHECK(p.ok());
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK_EQ(p.delay[i], 0);
        CHECK_EQ(p.offset[i], 0);
    }
}

TEST_CASE("room timing: a change moves a machine a step at a time (reach), searched whole only if nothing fits") {
    const auto r = three_and_one(0.5, 6, 8, 8); // (best: the far one 2 ahead, delay 4)
    tools::RoomTiming::Plan was;
    was.offset = {0, 0, 0, 6}; // (in use: 6 ahead)
    const auto p = tools::RoomTiming::solve(r, &was, 2);
    CHECK(p.ok());
    CHECK_EQ(p.offset[3] - p.offset[0], 4); // (two frames toward 2)
    for (std::size_t j = 0; j < 3; ++j) CHECK(tools::RoomTiming::late(r, p, 3, j) <= 0); // (still on time for the near ones)
    const auto whole = tools::RoomTiming::solve(r, &was, 0);
    CHECK_EQ(whole.offset[3] - whole.offset[0], 2);
}

// A cabinet out of the team (tools/self_spoken.hpp, docs/slow-players.md step 5): the machines' hash leaves out the
// bytes the game never reads of it, and only those.
#include "../tools/recording.hpp"
#include "../tools/self_spoken.hpp"

#include <vector>

namespace {
void put32(std::vector<uint8_t>& ram, uint32_t a, uint32_t v) {
    for (int k = 0; k < 4; ++k) ram[a + k] = static_cast<uint8_t>(v >> (24 - 8 * k));
}
} // namespace

TEST_CASE("self-spoken: the machines' hash leaves out only a node out of the team's unread bytes") {
    namespace ss = tools::self_spoken;
    std::vector<uint8_t> ram(0x800000, 0);
    for (std::size_t i = 0; i < ram.size(); ++i) ram[i] = static_cast<uint8_t>(i * 7 + 3);
    ram[ss::kNodeCount] = 2;
    put32(ram, ss::kNodeTable + 4 * 1, ss::kCopies + ss::kCopyBytes); // (node 0's copy: the second)
    put32(ram, ss::kNodeTable + 4 * 2, ss::kCopies);                  // (node 1's: the first)
    put32(ram, ss::kSyncFlag, 0xC0000001), put32(ram, ss::kTeamMask, 0xC0000000);
    CHECK_EQ(ss::net_hash(ram), tools::Recording::ram_hash(ram)); // (everyone in: the same hash)
    put32(ram, ss::kSyncFlag, 0x80000001), put32(ram, ss::kTeamMask, 0x80000000); // (node 1 out)
    CHECK(!ss::out_of_team(std::span<const uint8_t>(ram), 0));
    CHECK(ss::out_of_team(std::span<const uint8_t>(ram), 1));
    const uint64_t out = ss::net_hash(ram);
    ram[ss::kCopies + 0x100 + 0x30] ^= 0xFF;                                  // (its copy's record, an unread byte)
    ram[ss::kReceived + 0x100 + 2 * ss::kRecordBytes + 0x1F0] ^= 0xFF;        // (its received part's third record)
    CHECK_EQ(ss::net_hash(ram), out);
    ram[ss::kCopies + 0x100 + 0x100] ^= 0x01;                                 // (its flags word: read)
    CHECK(ss::net_hash(ram) != out);
    ram[ss::kCopies + 0x100 + 0x100] ^= 0x01;
    ram[ss::kCopies + ss::kCopyBytes + 0x100 + 0x30] ^= 0xFF;                 // (node 0's record: in the team, counted)
    CHECK(ss::net_hash(ram) != out);
}

TEST_CASE("self-spoken: a node joining back that only it has taken is still out to the others") {
    namespace ss = tools::self_spoken;
    std::vector<uint8_t> ram(0x800000, 0);
    const std::span<const uint8_t> view(ram);
    ram[ss::kNodeCount] = 4;
    put32(ram, ss::kSyncFlag, 0xF0000001), put32(ram, ss::kTeamMask, 0); // (in play: every node in sync)
    CHECK(!ss::out_to_others(view, 2));
    put32(ram, ss::kSyncFlag, 0), put32(ram, ss::kTeamMask, 0);          // (its game over: out to everyone)
    CHECK(ss::out_to_others(view, 2));
    CHECK(ss::out_of_team(view, 2));
    put32(ram, ss::kSyncFlag, 0x20000002);                               // (its continue: its own sync bit alone, net-cases g28o)
    CHECK(!ss::out_of_team(view, 2));                                    // (in, as its own board has it)
    CHECK(ss::out_to_others(view, 2));                                   // (out, as the others have it)
    put32(ram, ss::kSyncFlag, 0), put32(ram, ss::kTeamMask, 0xF0000000); // (the team taking it back: in)
    CHECK(!ss::out_to_others(view, 2));
    ram[ss::kNodeCount] = 1, put32(ram, ss::kTeamMask, 0), put32(ram, ss::kSyncFlag, 0x80000000); // (alone: as out_of_team)
    CHECK(!ss::out_to_others(view, 0));
}
