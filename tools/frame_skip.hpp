// Frame skip in network play (docs/slow-players.md, step 6): a machine too slow to draw every frame still runs every
// frame's logic and sends its inputs on time, but leaves out every other frame's drawing (the 2D, the GPU frame,
// showing it), so the room never waits for a PC that can run the game but not draw all of it. Sound is never skipped.
//
// The measure, a frame's work: the wall clock from one pace to the next, less the wait for the other players' inputs
// (this PC's own time for the frame: its run, its waits for its own other boards at the meetings (they are this PC's
// work too), its drawing, its rollback snapshot; the CPU taken by something else on the PC as well, which is what a
// slow PC is). Averaged over ~kAverage drawn frames: on once that average is over kOn of a frame's time, off once it
// has stayed under kOff for kCalmFrames drawn frames. Not by a frame ending late: a single frame a hair late (0.1-2 ms:
// the OS, time sync's nudges) turned it on for seconds on every window, each with 5-12 ms to spare (2026-11-26, the
// owner's three windows), and a frame late from waiting for a far player's inputs isn't this machine's to fix by
// drawing less. A frame over kSpike frames' time (a room set up, a state saved or loaded) is a one-off: left out.
//
// And only while it helps: once on, the frames' time over the next kJudged frames is compared with the drawn frames'
// before it. Leaving out half the drawing must save at least kHelps of what that drawing took (measured: `draw_ms`);
// when it doesn't, the time goes somewhere drawing less can't reach (this PC's other boards, or the game itself), and
// frame skip goes off again, not tried for kBackOff frames (doubled each time it didn't help, up to kBackOffMost). And
// off then too when the drawn frames since fit well in a frame (under kOff): the slowness has passed already.
// (2026-11-28, the owner's windows: every room of four cabinets starts with ~90 frames of the game's network test, the
// four boards each spinning on the network board's busy bit, ~20 ms a frame; frame skip came on there and the picture
// halved for ~5 s while the game ran no faster: 41 frames a second skipping, 42 not)
//
// And tried without now and then: once on, every kTry frames it is off for a trial, every frame drawn, judged afresh
// (its average from the trial's own frames). Still too slow: on again at once (the usual rule, after kAverage drawn
// frames), the next trial twice as far off (to kTryMost). Keeping up for kTrialFrames drawn frames: off. On and off go by
// kOn and kOff apart (so a frame or two doesn't switch it back and forth), and a PC at ~16 ms a frame drawing every frame
// keeps up, but drawing half its frames never comes under kOff: without a trial it stayed on for good.
//
// At most one frame skipped in a row: 30 pictures a second at worst, the game at full speed. Drawing only: nothing
// sent, nothing in the game, changes.
#pragma once

#include "recomp/frame_timing.hpp"

#include <algorithm>
#include <cstdint>

namespace tools {

class FrameSkip {
public:
    static constexpr double kOn = 1.0, kOff = 0.85;      // of a frame's time, the average work
    static constexpr double kAverage = 30;               // drawn frames the average runs over (an exponential one)
    static constexpr uint64_t kCalmFrames = 120;         // drawn frames under kOff before it is off
    static constexpr double kSpike = 3;                  // a frame over this many frames' time: a one-off, not counted
    static constexpr uint64_t kJudged = 60;              // frames (half of them drawn) after it came on, its help judged on
    static constexpr double kHelps = 0.5;                // of half the drawing's time: what it must save a frame
    static constexpr uint64_t kBackOff = 600, kBackOffMost = 9600; // frames before trying again when it didn't help (~10 s to ~2.8 min)
    static constexpr uint64_t kTry = 1200, kTryMost = 9600; // frames on before a trial without it (~21 s to ~2.8 min)
    static constexpr uint64_t kTrialFrames = 60;            // drawn frames a trial lasts, keeping up: off for good

    // (trial: off for a trial, every frame drawn; kept_off: the trial kept up, off)
    enum class Change { none, on, off, off_no_help, trial, kept_off };

    // A shown frame done: `work_ms` its work (above), `draw_ms` the part of it spent drawing (0 when skipped),
    // `skipped` whether it was one left undrawn. What changed, if anything.
    Change frame_end(double work_ms, double draw_ms, bool skipped) {
        ++frames_;
        const double budget = 1000.0 / recomp::FrameTiming::kRefreshHz;
        if (work_ms > kSpike * budget) { // (a one-off: left out)
            ++spikes_;
            skip_next_ = on_ && !skipped;
            return Change::none;
        }
        Change change = Change::none;
        if (on_ && judged_ < kJudged) { // (its help: the frames' time since it came on, drawn and not)
            judged_ms_ += work_ms;
            if (!skipped) judged_drawn_ms_ += work_ms, ++judged_drawn_;
            if (++judged_ == kJudged) {
                saved_ = before_ms_ - judged_ms_ / static_cast<double>(kJudged);
                if (judged_drawn_ && judged_drawn_ms_ / static_cast<double>(judged_drawn_) < kOff * budget) {
                    // (no longer needed: the drawn frames themselves well within a frame now, the slowness that
                    // turned it on passed already; off without waiting kCalmFrames)
                    on_ = false, calm_ = 0;
                    change = Change::off;
                } else if (saved_ < kHelps * before_draw_ms_ / 2) {
                    on_ = false, calm_ = 0, retry_at_ = frames_ + back_off_;
                    back_off_ = std::min(back_off_ * 2, kBackOffMost);
                    ++no_help_;
                    change = Change::off_no_help;
                }
            }
        }
        if (!skipped) {
            avg_ = seen_ ? avg_ + (work_ms - avg_) / kAverage : work_ms;
            draw_ = seen_ ? draw_ + (draw_ms - draw_) / kAverage : draw_ms;
            seen_ = true, ++drawn_;
            if (change == Change::none) {
                if (!on_ && frames_ >= retry_at_ && drawn_ >= static_cast<uint64_t>(kAverage) && avg_ > kOn * budget) {
                    on_ = true, calm_ = 0, judged_ = 0, judged_ms_ = 0, judged_drawn_ms_ = 0, judged_drawn_ = 0, before_ms_ = avg_, before_draw_ms_ = draw_;
                    if (trial_) try_every_ = std::min(try_every_ * 2, kTryMost), trial_ = false; // (still too slow)
                    try_at_ = frames_ + try_every_;
                    change = Change::on;
                } else if (!on_ && trial_ && drawn_ >= kTrialFrames) { // (every frame drawn and kept up: off it stays)
                    trial_ = false, try_every_ = kTry;
                    change = Change::kept_off;
                } else if (on_ && judged_ >= kJudged && frames_ >= try_at_) { // (a trial: off, every frame drawn, judged afresh)
                    on_ = false, calm_ = 0, trial_ = true;
                    seen_ = false, drawn_ = 0; // (the trial's average from its own frames)
                    change = Change::trial;
                } else if (on_) {
                    calm_ = avg_ < kOff * budget ? calm_ + 1 : 0;
                    if (calm_ >= kCalmFrames) {
                        on_ = false, calm_ = 0, try_every_ = kTry;
                        back_off_ = kBackOff; // (it helped: tried at once the next time)
                        change = Change::off;
                    }
                }
            }
        }
        skip_next_ = on_ && !skipped;
        skipped_ += skipped;
        return change;
    }
    bool skip_next() const { return skip_next_; }
    bool on() const { return on_; }
    double average_ms() const { return avg_; }
    double draw_ms() const { return draw_; }
    double saved_ms() const { return saved_; } // (the last judging's: a frame's time saved)
    uint64_t skipped() const { return skipped_; }
    uint64_t spikes() const { return spikes_; }
    uint64_t no_help() const { return no_help_; }
    uint64_t retry_in() const { return retry_at_ > frames_ ? retry_at_ - frames_ : 0; } // (frames before it may come on again)
    uint64_t next_trial_in() const { return try_at_ > frames_ ? try_at_ - frames_ : 0; } // (on: frames before its next trial)
    uint64_t try_every() const { return try_every_; }
    void reset() {
        on_ = false, skip_next_ = false, calm_ = 0, seen_ = false, avg_ = 0, draw_ = 0, drawn_ = 0;
        judged_ = 0, judged_ms_ = 0, judged_drawn_ms_ = 0, judged_drawn_ = 0, frames_ = 0, retry_at_ = 0, back_off_ = kBackOff;
        trial_ = false, try_at_ = 0, try_every_ = kTry;
    }

private:
    bool on_ = false, skip_next_ = false, seen_ = false, trial_ = false;
    uint64_t try_at_ = 0, try_every_ = kTry;
    double avg_ = 0, draw_ = 0, judged_ms_ = 0, judged_drawn_ms_ = 0, before_ms_ = 0, before_draw_ms_ = 0, saved_ = 0;
    uint64_t calm_ = 0, skipped_ = 0, drawn_ = 0, spikes_ = 0, judged_ = 0, judged_drawn_ = 0, frames_ = 0, retry_at_ = 0;
    uint64_t back_off_ = kBackOff, no_help_ = 0;
};

} // namespace tools
