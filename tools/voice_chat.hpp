// Room voice uses the default microphone and plays on the selected front output.
// PCM for the live-stream mix is tapped before local playback.
#pragma once

#include "net/session.hpp"
#include "microphone_permission.hpp"
#include "voice_transmit.hpp"
#include "voice_playback.hpp"

#include <SDL3/SDL.h>
#include <opus.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace tools {

// The test page consumes samples locally and does not need a room or shortcut.
template<class Microphone, class Time>
std::string_view update_microphone_test(Microphone& mic, bool page_open, bool mute, Time now) {
    if (!page_open || mute) {
        mic.stop();
        return page_open ? "Audio disabled" : "";
    }
    mic.read(now, [](const auto&) {});
    return mic.status(now);
}

class VoiceMicrophone {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr int kRate = 48000;
    static constexpr int kSamples = kRate / 50;
    static constexpr int kFrameBytes = kSamples * static_cast<int>(sizeof(int16_t));
    static constexpr auto kHold = std::chrono::milliseconds(350);
    static constexpr SDL_AudioSpec kSpec{SDL_AUDIO_S16, 1, kRate};
    using Frame = std::array<int16_t, kSamples>;

    VoiceMicrophone() = default;
    VoiceMicrophone(const VoiceMicrophone&) = delete;
    VoiceMicrophone& operator=(const VoiceMicrophone&) = delete;
    ~VoiceMicrophone() { stop(); }

    template<class Consume>
    void read(Clock::time_point now, Consume consume) {
        if (!attempted_) {
            started_ = now;
            error_.clear();
#ifdef __APPLE__
            const char* driver = SDL_GetCurrentAudioDriver();
            if (driver && std::string_view(driver) == "coreaudio") {
                const auto permission = request_microphone_permission();
                if (permission != MicrophonePermission::granted) {
                    error_ = permission == MicrophonePermission::pending ? "Waiting for macOS permission" : "Microphone permission denied";
                    return;
                }
            }
#endif
            attempted_ = true;
            stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_RECORDING, &kSpec, nullptr, nullptr);
            if (!stream_ || !SDL_ResumeAudioStreamDevice(stream_)) {
                fail();
                return;
            }
        }
        if (!stream_) return;
        const int bytes = SDL_GetAudioStreamAvailable(stream_);
        if (bytes < 0) {
            fail();
            return;
        }
        if (bytes > 6 * kFrameBytes) {
            SDL_ClearAudioStream(stream_);
            return;
        }
        for (int i = 0; i < bytes / kFrameBytes; ++i) {
            Frame pcm;
            const int read = SDL_GetAudioStreamData(stream_, pcm.data(), kFrameBytes);
            if (read < 0) fail();
            if (read != kFrameBytes) break;
            if (has_voice(pcm)) signal_until_ = now + kHold;
            consume(pcm);
        }
    }

    void stop() {
        if (stream_) SDL_DestroyAudioStream(std::exchange(stream_, nullptr));
        attempted_ = false;
        signal_until_ = {};
    }

    const std::string& error() const { return error_; }
    bool listening() const { return stream_ != nullptr; }
    bool signal_detected(Clock::time_point now) const { return now < signal_until_; }

    std::string_view status(Clock::time_point now) const {
        if (!error_.empty()) return error_;
        if (signal_detected(now)) return "Sound detected";
        if (now - started_ < std::chrono::milliseconds(600)) return "Listening...";
        return "No sound detected";
    }

    static bool has_voice(const Frame& samples) {
        return signal_level(samples) > 0;
    }

    static int signal_level(const Frame& samples) {
        int energy = 0;
        for (int16_t sample : samples) energy += std::abs(static_cast<int>(sample));
        return energy > 120 * kSamples ? energy / kSamples : 0;
    }

private:
    void fail() {
        error_ = "Microphone unavailable";
        SDL_Log("Voice microphone: %s", SDL_GetError());
        if (stream_) SDL_DestroyAudioStream(std::exchange(stream_, nullptr));
    }

    SDL_AudioStream* stream_ = nullptr;
    bool attempted_ = false;
    Clock::time_point started_{}, signal_until_{};
    std::string error_;
};

class VoiceChat {
public:
    using Clock = std::chrono::steady_clock;
    enum class Activity { off, idle, listening, speaking };
    using PcmSink = std::function<void(std::size_t, const VoiceMicrophone::Frame&)>;

    VoiceChat() = default;
    VoiceChat(const VoiceChat&) = delete;
    VoiceChat& operator=(const VoiceChat&) = delete;
    ~VoiceChat() { close(); }
    void stop() { close(); }

    void update(net::Session& session, bool enabled, bool talk, SDL_AudioDeviceID output, int volume, const PcmSink& live = {}) {
        if (output != output_) {
            close_playback();
            output_ = output;
        }
        if (!session.set_voice_enabled(enabled)) {
            close();
            error_ = "Waiting for approved voice relay";
            return;
        }
        if (!enabled) {
            close();
            return;
        }

        const auto now = Clock::now();
        const auto available = session.voice_peers();
        for (std::size_t seat = 0; seat < peers_.size(); ++seat) {
            auto& peer = peers_[seat];
            if (!available[seat]) { peer.close(); playback_.clear(seat); }
        }
        available_ = available;
        for (auto& packet : session.receive_voice()) play(packet.seat, packet.data, now, live);
        play_mix(volume, now);

        // Keep the authorized room's input device stable. Unarmed PCM is discarded.
        const bool has_listener = std::any_of(available.begin(), available.end(), [](bool value) { return value; });
        if (!talk && armed_) transmission_.reset();
        armed_ = talk;
        capture(session, has_listener, talk, now, live);
    }

    const std::string& error() const { return error_; }

    Activity peer_activity(std::size_t seat, bool enabled, Clock::time_point now) const {
        if (!enabled || !available_[seat]) return Activity::off;
        return now < peers_[seat].speaking_until ? Activity::speaking : Activity::idle;
    }

    Activity local_activity(bool enabled, Clock::time_point now) const {
        if (!enabled || !error_.empty()) return Activity::off;
        if (!armed_) return Activity::idle;
        if (now < speaking_until_) return Activity::speaking;
        return Activity::listening;
    }

private:
    static constexpr int kRate = VoiceMicrophone::kRate;
    static constexpr int kSamples = VoiceMicrophone::kSamples;
    static constexpr int kFrameBytes = VoiceMicrophone::kFrameBytes;
    static constexpr auto kHold = VoiceMicrophone::kHold;

    struct Peer {
        OpusDecoder* decoder = nullptr;
        Clock::time_point speaking_until{};
        bool attempted = false;
        void close() {
            if (decoder) opus_decoder_destroy(std::exchange(decoder, nullptr));
            speaking_until = {};
            attempted = false;
        }
    };

    void play(std::size_t seat, const std::vector<uint8_t>& data, Clock::time_point now, const PcmSink& live) {
        auto& peer = peers_[seat];
        const auto size = static_cast<opus_int32>(data.size());
        if (opus_packet_get_nb_samples(data.data(), size, kRate) != kSamples) return;
        if (!peer.attempted) {
            peer.attempted = true;
            peer.decoder = opus_decoder_create(kRate, 1, nullptr);
        }
        if (!peer.decoder) return;
        std::array<int16_t, kSamples> pcm;
        if (opus_decode(peer.decoder, data.data(), size, pcm.data(), kSamples, 0) != kSamples) return;
        if (VoiceMicrophone::has_voice(pcm)) peer.speaking_until = now + kHold;
        if (live) live(seat, pcm);
        playback_.push(seat, pcm);
    }

    void close_playback() {
        if (speaker_) SDL_DestroyAudioStream(std::exchange(speaker_, nullptr));
        playback_.reset(); retry_playback_ = {};
    }
    void play_mix(int volume, Clock::time_point now) {
        if (playback_.empty()) return;
        if (!speaker_) {
            if (now < retry_playback_) return;
            speaker_ = SDL_OpenAudioDeviceStream(output_, &VoiceMicrophone::kSpec, nullptr, nullptr);
            if (!speaker_ || !SDL_ResumeAudioStreamDevice(speaker_)) {
                if (speaker_) SDL_DestroyAudioStream(std::exchange(speaker_, nullptr));
                retry_playback_ = now + std::chrono::seconds(2); return;
            }
        }
        int queued = SDL_GetAudioStreamQueued(speaker_);
        if (queued < 0) { close_playback(); retry_playback_ = now + std::chrono::seconds(2); return; }
        if (queued > 6 * kFrameBytes) { SDL_ClearAudioStream(speaker_); queued = 0; }
        // A single team bus limits the combined voices, independently of local PTT.
        while (queued < 2 * kFrameBytes) {
            auto pcm = playback_.pull(volume);
            if (!pcm) break;
            if (!SDL_PutAudioStreamData(speaker_, pcm->data(), kFrameBytes)) break;
            queued += kFrameBytes;
        }
    }

    void capture(net::Session& session, bool has_listener, bool talk, Clock::time_point now, const PcmSink& live) {
        error_.clear();
        microphone_.read(now, [&](const auto& pcm) {
            if (!talk) return; // Never encode, retain or transmit while the shortcut is off.
            if (!transmission_.process(pcm, [&](const VoiceTransmission::Packet& packet) {
                    if (live) live(net::kMaxSeats, packet.pcm);
                    if (has_listener) session.send_voice(packet.encoded);
                })) error_ = "Voice encoder unavailable";
            if (transmission_.speech()) speaking_until_ = now + kHold;
        });
        if (!microphone_.error().empty()) error_ = microphone_.error();
    }

    void close() {
        microphone_.stop();
        close_playback();
        transmission_.reset(); armed_ = false; speaking_until_ = {};
        for (auto& peer : peers_) peer.close();
        available_.fill(false);
        error_.clear();
    }

    SDL_AudioDeviceID output_ = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    VoiceMicrophone microphone_;
    VoiceTransmission transmission_;
    VoicePlayback playback_;
    SDL_AudioStream* speaker_ = nullptr;
    Clock::time_point retry_playback_{};
    bool armed_ = false;
    Clock::time_point speaking_until_{};
    std::array<Peer, net::kMaxSeats> peers_{};
    std::array<bool, net::kMaxSeats> available_{};
    std::string error_;
};

} // namespace tools
