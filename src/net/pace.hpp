// The pace of a reliable channel, kept in step with the line (docs/sending.md, "The design"): the line's speed and
// how long our datagrams wait in its queues, measured many times a frame, the pace kept under the speed so the queue
// stays empty and a player's buttons never wait behind our own transfers.
//
// Measures: every datagram to the other machine carries our clock (on_sent: and how many bytes we'd sent to it by
// then); every one back the newest of ours it had and its own clock when that came (on_echo). From them:
// - the queue: their clock at the arrival less ours at the sending is the clocks' offset plus the way plus the queue;
//   the least over 10 s is the offset plus the way, the rest the queue (no clocks need to agree). The least over the
//   last 30 ms is taken, so jitter and a Wi-Fi line's bunching (some datagrams delayed, the next not) aren't a queue;
// - the line's speed, as it arrives: the bytes sent between two datagrams ~80 ms apart at their end over the time
//   between their arrivals there (their clock: acknowledgements bunching on the way back change nothing). While a queue
//   stands, that is the line's speed itself.
// The pace:
// - start: from `start`, half as much again each round trip while the queue (its newest sample) stays under 4 ms, the
//   bytes arrive as fast as they were sent, and there's more to send than it lets out; then the queue drained at half
//   the line's speed;
// - 90% of the line's speed (a tenth kept for the buttons and others' traffic); the queue past 5 ms (a third of a frame):
//   the line's speed taken as what is arriving now (it has slowed: a mobile line, another upload) and 75% of it until
//   the queue is under 2 ms (half while it's over 10, a quarter while a sample is past 24 ms: the line fell);
// - more to send and no queue (under 1 ms) for a whole round trip: the line's speed taken 3% higher (a line faster than the start
//   found, or one grown faster, climbed to in a second or two; overshooting by 3% of a round trip at most, which the
//   queue's rule then finds). No probes (BBR's 125% for a round trip queued up to a quarter of it: 10 ms and more).
// - a noisy line (jitter delivered in order: Wi-Fi, mobile): a drain whose queue stops falling has found the line's own
//   noise, taken off the queue for 10 s; there the pace climbs while no queue shows past the noise, faster the longer it
//   climbs, and with noise past 10 ms the line's speed is lowered only once the bytes arrive slower than they went
//   (update, trusted).
#pragma once

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <deque>

namespace net {

class LinePace {
public:
    using Clock = std::chrono::steady_clock;
    // (ms: a queue past kQueueHigh acted on, under kQueueLow drained, under kQueueEmpty empty enough to climb; the start
    // stops at kQueueStart's newest sample; past kFlood one sample is enough, more than jitter or bunching give)
    static constexpr double kQueueHigh = 5, kQueueLow = 2, kQueueEmpty = 1, kQueueStart = 4, kFlood = 24;
    static constexpr double kCruise = 0.9, kDrain = 0.75, kDrainHard = 0.5, kDrainFlood = 0.25, kClimb = 1.03;
    static constexpr double kLeast = 16e3; // (bytes a second: never below, a channel must still move)
    static constexpr double kClimbMost = 1.25;
    static constexpr int32_t kFullSpanUs = 300000;
    static constexpr double kFull = 0.9;
    static constexpr double kNoiseMost = 50; // (ms)

    LinePace() = default;
    LinePace(double start, double most) : rate_(start), most_(most) {}

    // A datagram to it: our clock written in it, and its size.
    void on_sent(uint32_t stamp, std::size_t bytes) {
        sent_bytes_ += bytes + 28;
        sent_.push_back({stamp, sent_bytes_});
        while (sent_.size() > 4096) sent_.pop_front();
    }
    // One of ours (`stamp`) came at `arrival` (their clock, microseconds).
    void on_echo(uint32_t stamp, uint32_t arrival, Clock::time_point now) {
        delay(arrival - stamp, now);
        // (the bytes we'd sent by then: ours written in order, so found from the back)
        uint64_t by = 0;
        bool found = false;
        for (auto it = sent_.rbegin(); it != sent_.rend(); ++it)
            if (it->first == stamp) {
                by = it->second, found = true;
                break;
            } else if (static_cast<int32_t>(it->first - stamp) < 0)
                break;
        if (!found) return;
        arrivals_.push_back({arrival, stamp, by});
        long_.push_back({arrival, stamp, by}); // (the oldest kept at least kFullSpanUs back)
        while (long_.size() > 2 && static_cast<int32_t>(arrival - long_[1].arrival) >= kFullSpanUs) long_.pop_front();
        while (arrivals_.size() > 1 && static_cast<int32_t>(arrival - arrivals_[1].arrival) >= 80000) arrivals_.pop_front();
        const Arrival& then = arrivals_.front();
        const int32_t us = static_cast<int32_t>(arrival - then.arrival), sent_us = static_cast<int32_t>(stamp - then.stamp);
        if (us >= 60000 && by > then.by) {
            // (and how fast those same bytes were sent: more sent than arrives, the line is full)
            arriving_ = static_cast<double>(by - then.by) * 1e6 / us, arriving_at_ = now;
            sending_ = sent_us > 0 ? static_cast<double>(by - then.by) * 1e6 / sent_us : arriving_;
            line_ = std::max(line_, arriving_);
        }
    }
    void on_rtt(int ms) {
        if (ms > 0) rtt_ms_ = ms;
    }
    // Each turn: `wanted` (more waited to go than the pace let out since the last turn).
    void update(Clock::time_point now, bool wanted) {
        if (phase_at_ == Clock::time_point{}) round_at_ = phase_at_ = now;
        wanted_ = wanted_ || wanted;
        const bool fresh = delay_at_ != Clock::time_point{} && now - delay_at_ < std::chrono::milliseconds(250);
        const auto round = std::chrono::milliseconds(std::max(20, rtt_ms_));
        // (the line's own noise taken off: a jittery line delivering in order (Wi-Fi, mobile) holds each datagram behind
        // a late one, which reads as a queue that no pace drains: the pace stayed under the line, each drain taking its own
        // pace for the line's speed (a 1.6 MB state at 55 KB/s on an 8 MB/s Wi-Fi with 30 ms of jitter, the room stood
        // 30 s: net-cases g35o/g36o, 2026-12-05). Learned only where a drain stops draining: our queue falls all through a
        // drain (at a quarter of the line or more), so a queue whose least is flat for two round trips (100 ms at least) in
        // a drain of four (200 ms at least), and never past 50 ms (a line that fell: rate-drop's queue rose to 265 ms), is
        // the line's own: taken off up to where it reaches less the threshold, so the queue counts once past the noise. A
        // clean line's drains always empty its queue: nothing learned, the pace as before. Kept 10 s, as the way's least. Tried before: WebRTC's adaptive threshold (half the
        // samples' spread, or the queue measured while idle): our own pacing spreads them too, and on clean lines a
        // standing queue of 8-10 ms came back; the noise learned from every drain: clean lines' queues hidden, 2026-12-05)
        if (noise_ > 0 && now - noise_at_ > std::chrono::seconds(10)) noise_ = 0;
        const double q = fresh ? std::max(0.0, queue_ms_ - noise_) : 0.0;
        // (the newest sample alone: in the start, where the pace grows each round, and past 24 ms anywhere, more than
        // jitter or a Wi-Fi line's bunching give, acted on without the 30 ms's wait)
        const double raw = fresh ? std::max(0.0, raw_queue_ms_ - noise_) : 0.0;
        const bool flooded = raw > kFlood;
        const bool measured = arriving_at_ != Clock::time_point{} && now - arriving_at_ < std::chrono::milliseconds(250);
        const bool round_over = now - round_at_ >= round;
        if (round_over) wanted_round_ = wanted_, wanted_ = false, round_at_ = now;
        switch (phase_) {
        case Phase::start:
            // (out once our datagrams queue, or less arrives than we send: the line's speed reached)
            // (less arriving judged at each round's end, two rounds running: a Wi-Fi line's bunched arrivals can look
            // slow for one, and the start stopped at a quarter of a 2 MB/s line)
            if (round_over) short_rounds_ = measured && arriving_ < 0.8 * sending_ ? short_rounds_ + 1 : 0;
            if (line_ > 0 && (raw >= kQueueStart || short_rounds_ >= 2)) {
                if (measured) line_ = arriving_;
                enter(Phase::drain, now);
            } else if (round_over && wanted_round_)
                rate_ = std::min(most_, rate_ * 1.5);
            break;
        case Phase::drain:
            if (fresh && q < drain_least_ - 1) drain_least_ = drain_most_ = q, drain_least_at_ = now;
            else if (fresh) drain_most_ = std::max(drain_most_, q);
            if (q >= kQueueLow && fresh && now - phase_at_ >= std::max(4 * round, std::chrono::milliseconds(200)) &&
                now - drain_least_at_ >= std::max(2 * round, std::chrono::milliseconds(100)) && drain_most_ <= kNoiseMost) {
                noise_ = std::min(kNoiseMost, noise_ + std::max(drain_least_, drain_most_ - kQueueHigh)), noise_at_ = now;
                enter(Phase::cruise, now);
            } else if (q < kQueueLow)
                enter(Phase::cruise, now);
            else if (measured && (q > kQueueHigh || flooded) && trusted()) line_ = std::min(line_, arriving_); // (the queue standing: what arrives is the line)
            break;
        case Phase::cruise:
            if (q > kQueueHigh || flooded) {
                if (measured && trusted()) line_ = std::min(line_, arriving_);
                enter(Phase::drain, now);
            } else if (round_over && wanted_round_ && q < (noise_ > 0 ? kQueueHigh : kQueueEmpty)) {
                // (more to send, no queue for a round: the line may carry more; 3% a round. On a noisy line, no queue past
                // its noise, and a little more each four rounds running, a quarter at most: its start stopped at the
                // noise, far under the line, which is reached in a second or so, not in six)
                line_ = std::min(most_, line_ * (noise_ > 0 ? std::min(kClimbMost, std::pow(kClimb, 1 + climbs_ / 4.0)) : kClimb));
                ++climbs_;
            } else if (round_over)
                climbs_ = 0;
            break;
        }
        if (phase_ != Phase::start && line_ > 0) {
            const double gain = phase_ == Phase::drain ? (flooded ? kDrainFlood : q > 2 * kQueueHigh || drain_hard_ ? kDrainHard : kDrain)
                                                       : kCruise;
            rate_ = std::clamp(gain * line_, kLeast, most_);
        }
    }
    double rate() const { return rate_; }
    double line() const { return line_; }
    double queue_ms() const { return queue_ms_; }
    double noise_ms() const { return noise_; }
    const char* phase() const {
        switch (phase_) {
        case Phase::start: return "start";
        case Phase::drain: return "drain";
        case Phase::cruise: return "cruise";
        }
        return "?";
    }

private:
    enum class Phase { start, drain, cruise };
    static bool less(uint32_t a, uint32_t b) { return static_cast<int32_t>(a - b) < 0; }
    // (what arrives taken for the line's speed while a queue stands: always, but on a line whose noise is past twice the
    // queue's threshold only once the line is full too, the same bytes over the newest kFullSpanUs arriving under kFull of
    // the speed they went at. Its noise rises with the pace, what arrives over 80 ms swings with it, and the queue's level
    // tells little: taken as the line at each drain, the pace fell to a fifth and climbed back, again and again. A
    // queue's growth is what shows there (WebRTC's delay trend, as bytes))
    bool trusted() const {
        if (noise_ < 2 * kQueueHigh) return true;
        if (long_.size() < 2) return false;
        const Arrival& last = long_.back();
        const Arrival& first = long_.front();
        const int32_t us = static_cast<int32_t>(last.arrival - first.arrival), sent_us = static_cast<int32_t>(last.stamp - first.stamp);
        if (us < kFullSpanUs || last.by <= first.by) return false;
        return sent_us <= 0 || static_cast<double>(sent_us) < kFull * us; // (came slower: took longer)
    }
    void enter(Phase p, Clock::time_point now) {
        if (p == Phase::drain) climbs_ = 0, drain_least_ = 1e9, drain_most_ = 0, drain_least_at_ = now;
        drain_hard_ = phase_ == Phase::start && p == Phase::drain; // (the start's queue: drained at half)
        phase_ = p, phase_at_ = now;
    }
    void delay(uint32_t raw, Clock::time_point now) {
        // (the least over 10 s: ten 1-second bins)
        const int64_t bin = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
        if (bins_.empty() || bins_.back().second != bin) {
            bins_.push_back({raw, bin});
            while (bins_.size() > 10) bins_.pop_front();
        } else if (less(raw, bins_.back().first))
            bins_.back().first = raw;
        uint32_t base = bins_.front().first;
        for (const auto& b : bins_)
            if (less(b.first, base)) base = b.first;
        recent_.push_back({now, raw});
        while (!recent_.empty() && now - recent_.front().first > std::chrono::milliseconds(30)) recent_.pop_front();
        uint32_t least = recent_.front().second;
        for (const auto& s : recent_)
            if (less(s.second, least)) least = s.second;
        queue_ms_ = std::max(0.0, static_cast<int32_t>(least - base) / 1000.0);

        // (the start's: the least of the last three, so that one late sample (this machine busy a moment) doesn't end it)
        uint32_t last3 = raw;
        for (std::size_t i = recent_.size() >= 3 ? recent_.size() - 3 : 0; i < recent_.size(); ++i)
            if (less(recent_[i].second, last3)) last3 = recent_[i].second;
        raw_queue_ms_ = std::max(0.0, static_cast<int32_t>(last3 - base) / 1000.0);
        delay_at_ = now;
    }

    double rate_ = 256e3, most_ = 16e6, line_ = 0;
    int rtt_ms_ = 100;
    Phase phase_ = Phase::start;
    bool drain_hard_ = false;

    int short_rounds_ = 0;
    Clock::time_point phase_at_{}, round_at_{}, delay_at_{}, arriving_at_{};
    bool wanted_ = false, wanted_round_ = false;
    std::deque<std::pair<uint32_t, int64_t>> bins_;
    std::deque<std::pair<Clock::time_point, uint32_t>> recent_;
    double queue_ms_ = 0, raw_queue_ms_ = 0;
    // (our clock in each datagram sent, and the bytes sent by then; their arrivals at the other end)
    uint64_t sent_bytes_ = 0;
    std::deque<std::pair<uint32_t, uint64_t>> sent_;
    struct Arrival {
        uint32_t arrival, stamp;
        uint64_t by;
    };
    std::deque<Arrival> arrivals_;
    std::deque<Arrival> long_; // (the newest 300 ms's and one more: trusted)
    // (the line's own noise in the queue, ms, and when learned; this drain's least queue and when it was set)
    double noise_ = 0, drain_least_ = 1e9, drain_most_ = 0;
    Clock::time_point noise_at_{}, drain_least_at_{};
    int climbs_ = 0;
    double arriving_ = 0, sending_ = 0;
};

// One way's timing on a channel: the newest clock of theirs we've had and when it came (our clock), sent back with
// ours on every datagram; the last of ours they sent back (each taken once).
struct OneWay {
    uint32_t their_stamp = 0, their_arrival = 0;
    bool have = false;
    uint32_t last_echo = 0;
    bool echoed = false;
};

} // namespace net
