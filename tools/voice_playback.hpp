#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <optional>

namespace tools {
// Fixed playback gain only: no automatic levelling or PTT-dependent attenuation.
class VoicePlayback {
public:
    using Frame = std::array<int16_t, 960>;
    static constexpr std::size_t kSeats = 4;
    static int volume(int value) { return std::clamp(value, 0, 500); }
    // The UI's 100% baseline is a fixed 2.5x gain; saved values remain actual gain percentages.
    static int display(int actual) { return static_cast<int>(std::lround(static_cast<float>(volume(actual)) / 2.5f)); }
    static int actual(int shown) { return static_cast<int>(std::lround(static_cast<float>(std::clamp(shown, 0, 200)) * 2.5f)); }
    static int step(int value, int direction) { return actual(display(value) + direction * 10); }
    void push(std::size_t seat, const Frame& pcm) {
        if (seat >= queues_.size()) return;
        auto& q = queues_[seat];
        if (q.size() >= 12) q.pop_front();
        q.push_back(pcm);
    }
    void clear(std::size_t seat) { if (seat < queues_.size()) queues_[seat].clear(); }
    bool empty() const {
        return std::all_of(queues_.begin(), queues_.end(), [](const auto& q) { return q.empty(); });
    }
    void reset() { for (auto& q : queues_) q.clear(); gain_ = 1; }
    std::optional<Frame> pull(int percent) {
        if (empty()) return {};
        std::array<float, 960> mixed{};
        for (auto& q : queues_) {
            if (q.empty()) continue;
            for (std::size_t i = 0; i < mixed.size(); ++i) mixed[i] += q.front()[i];
            q.pop_front();
        }
        const float target = static_cast<float>(volume(percent)) / 100;
        Frame result{};
        for (std::size_t i = 0; i < result.size(); ++i) {
            // Ramp setting changes over one 20ms frame. Mute takes effect immediately.
            const float gain = target == 0 ? 0 : gain_ + (target - gain_) * static_cast<float>(i + 1) / 960;
            const float sample = mixed[i] * gain;
            const float magnitude = std::abs(sample);
            // Transparent below 24000; a smooth knee approaches 32000 without hard clipping.
            const float limited = magnitude <= 24000 ? magnitude :
                24000 + (magnitude - 24000) * 8000 / (8000 + magnitude - 24000);
            result[i] = static_cast<int16_t>(std::copysign(limited, sample));
        }
        gain_ = target;
        return result;
    }
private:
    std::array<std::deque<Frame>, kSeats> queues_;
    float gain_ = 1;
};
} // namespace tools
