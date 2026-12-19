#pragma once

#include <opus.h>
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <deque>
#include <vector>

namespace tools {

// Input edges, never key-repeat events. An unsafe context requires a fresh press.
class VoiceShortcut {
public:
    bool update(bool allowed, bool pressed, bool toggle, uint64_t room, bool menu_open = false) {
        const bool same_context = allowed && allowed_ && room == room_ && toggle == toggle_;
        if (menu_open) resume_from_menu_ = same_context && (!menu_open_ || resume_from_menu_);
        const bool resuming = !menu_open && menu_open_ && resume_from_menu_ && same_context;
        if (!same_context || menu_open || menu_open_) {
            active_ = false;
            down_ = false;
            // Menu samples are muted, not physical releases. Keep an existing
            // focus/session block until gameplay sees the input released.
            if (!menu_open) blocked_ = pressed && (!resuming || blocked_);
        }
        room_ = room;
        toggle_ = toggle;
        allowed_ = allowed;
        menu_open_ = menu_open;
        if (!allowed || menu_open) return false;
        if (blocked_) { if (!pressed) blocked_ = false; return false; }
        if (toggle) { if (down_ && !pressed) active_ = !active_; }
        else active_ = pressed;
        down_ = pressed;
        return active_;
    }
private:
    bool allowed_ = false, menu_open_ = false, resume_from_menu_ = false;
    bool active_ = false, down_ = false, blocked_ = false, toggle_ = false;
    uint64_t room_ = 0;
};

// Each frame is 20ms. Keep 100ms before speech and 300ms after its last detection.
// Opus's speech/DTX decision is combined with a minimum level, not the HUD icon.
class VoiceTransmission {
public:
    using Frame = std::array<int16_t, 960>;
    struct Packet { Frame pcm; std::vector<uint8_t> encoded; };
    ~VoiceTransmission() { if (encoder_) opus_encoder_destroy(encoder_); }
    VoiceTransmission() = default;
    VoiceTransmission(const VoiceTransmission&) = delete;
    VoiceTransmission& operator=(const VoiceTransmission&) = delete;
    bool speech() const { return speech_; }
    void reset() {
        pending_.clear(); tail_ = 0; speech_ = false;
        if (encoder_) opus_encoder_ctl(encoder_, OPUS_RESET_STATE);
    }
    template<class Send> bool process(const Frame& pcm, Send send) {
        if (!encoder_) {
            encoder_ = opus_encoder_create(48000, 1, OPUS_APPLICATION_VOIP, nullptr);
            if (!encoder_) return false;
            opus_encoder_ctl(encoder_, OPUS_SET_BITRATE(24000));
            opus_encoder_ctl(encoder_, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
            opus_encoder_ctl(encoder_, OPUS_SET_DTX(1));
        }
        Packet packet{pcm, std::vector<uint8_t>(512)};
        const int size = opus_encode(encoder_, pcm.data(), 960, packet.encoded.data(), 512);
        if (size <= 0) return false;
        packet.encoded.resize(static_cast<std::size_t>(size));
        opus_int32 quiet = 0;
        opus_encoder_ctl(encoder_, OPUS_GET_IN_DTX(&quiet));
        int energy = 0;
        for (const auto sample : pcm) energy += std::abs(static_cast<int>(sample));
        speech_ = !quiet && energy > 120 * 960;
        if (speech_) {
            tail_ = 15;
            for (const auto& previous : pending_) send(previous);
            pending_.clear();
            send(packet);
        } else if (tail_ > 0) {
            --tail_; send(packet);
        } else {
            pending_.push_back(std::move(packet));
            if (pending_.size() > 5) pending_.pop_front();
        }
        return true;
    }
private:
    OpusEncoder* encoder_ = nullptr;
    std::deque<Packet> pending_;
    int tail_ = 0;
    bool speech_ = false;
};
} // namespace tools
