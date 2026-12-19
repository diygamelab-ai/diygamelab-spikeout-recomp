#pragma once

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <mutex>
#include <memory>
#include "ui/test_hud.hpp"
#include "live_controller_hud.hpp"
#include "live_art.hpp"
#include "live_settings.hpp"
#include "live_music.hpp"
#include <numeric>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#ifndef _WIN32
#include <poll.h>
#endif
#include <vector>

namespace tools {

class LiveStream {
public:
    enum class Scene { game, menu, wide, privacy, waiting };
    enum class State { idle, connecting, streaming, stopping, failed };
    static constexpr int kWidth = 496, kHeight = 384, kRate = 30, kAudioRate = 44100;
    static constexpr std::size_t kSeats = 4;

    ~LiveStream() { stop(); join(); }
    State state() const { return state_.load(); }
    bool running() const { return capture_.load(); }
    uint64_t repeated() const { return repeated_.load(); }

    struct Output { int width, height, picture_width; const char* bitrate; };
    static Output output(LiveQuality quality) {
        static constexpr Output sizes[] = {{1280, 720, 930, "4M"}, {1920, 1080, 1396, "14M"},
                                           {2560, 1440, 1860, "21M"}, {3840, 2160, 2792, "42M"}};
        return sizes[static_cast<std::size_t>(quality)];
    }
    static SDL_Rect viewport(Output size, std::size_t views, std::size_t seat) {
        const int left = (size.width - size.picture_width) / 2;
        if (views == 1) return {left, 0, size.picture_width, size.height};
        if (views == 2) {
            const int width = std::min(size.width / 2, size.height * kWidth / kHeight);
            const int height = width * kHeight / kWidth;
            const int margin = (size.width - 2 * width) / 2;
            return {margin + static_cast<int>(seat) * width, (size.height - height) / 2, width, height};
        }
        return {left + static_cast<int>(seat % 2) * size.picture_width / 2,
                static_cast<int>(seat / 2) * size.height / 2, size.picture_width / 2, size.height / 2};
    }
    static SDL_Rect side_viewport(Output size, std::size_t views, std::size_t tile) {
        const auto view = viewport(size, views, views == 1 ? 0 : tile);
        const int left = viewport(size, views, 0).x;
        const int right = size.width - left;
        return tile % 2 == 0 ? SDL_Rect{0, view.y, left, view.h}
                             : SDL_Rect{right, view.y, size.width - right, view.h};
    }
    void set_hud(std::vector<ui::HudPixel> pixels) {
        std::lock_guard guard(frame_lock_);
        hud_ = std::make_shared<const std::vector<ui::HudPixel>>(std::move(pixels));
    }

    void set_scene(Scene scene) {
        std::lock_guard guard(frame_lock_);
        if (scene_ == scene) return;
        scene_ = scene;
        window_.reset();
    }

    void window_picture(Scene scene, std::vector<uint32_t> pixels, int width, int height) {
        std::lock_guard guard(frame_lock_);
        if (scene_ == scene) window_ = std::make_shared<WindowPicture>(WindowPicture{std::move(pixels), width, height});
    }

    void set_joystick(bool show) { joystick_ = show; }

    void set_art(std::shared_ptr<LiveArt> art) {
        std::lock_guard guard(frame_lock_);
        new_art_ = std::move(art);
    }

    void set_mix(LiveMix mix) {
        std::lock_guard guard(audio_lock_);
        mix_ = mix;
        if (!mix_.room_voice) for (auto& channel : voice_) channel.clear();
        if (!mix_.microphone) microphone_.clear();
    }

    void set_music(std::shared_ptr<const LiveMusicSamples> track) {
        std::lock_guard guard(audio_lock_);
        track_ = std::move(track);
    }

    void start(std::string destination, LiveQuality quality, std::filesystem::path art_directory = {}, LiveArtProfiles art_options = {}) {
        if (state() != State::idle && state() != State::failed) return;
        join();
        {
            std::lock_guard guard(frame_lock_);
            pending_ = {};
            direct_ = {};
            ready_.clear();
            hud_.reset();
            window_.reset();
            new_art_.reset();
            ++picture_generation_;
        }
        {
            std::lock_guard guard(audio_lock_);
            audio_.clear();
            microphone_.clear();
            for (auto& channel : voice_) channel.clear();
        }
        repeated_ = 0;
        state_ = State::connecting;
        capture_ = true;
        worker_ = std::jthread([this, destination = std::move(destination), quality,
                                art_directory = std::move(art_directory), art_options](std::stop_token stop) {
            run(stop, destination, quality, art_directory, art_options);
        });
    }

    void stop() {
        capture_ = false;
        if (state() == State::connecting || state() == State::streaming) state_ = State::stopping;
        worker_.request_stop();
    }

    void join() {
        if (worker_.joinable()) worker_.join();
    }

    static bool sample(uint64_t frame) {
        // 57.52416 game frames per second, sampling 30 without changing the game clock.
        return frame != 0 && frame * 93750 / 179763 != (frame - 1) * 93750 / 179763;
    }

    void reset_pictures() {
        std::lock_guard guard(frame_lock_);
        pending_ = {};
        direct_ = {};
        ready_.clear();
        ++picture_generation_;
    }

    void picture(std::size_t seat, uint64_t frame, std::span<const uint32_t> pixels, std::size_t views, LiveControls controls,
                 LiveFighter fighter = LiveFighter::none, bool solo = false) {
        if (!running() || !views || views > kSeats || pixels.size() != kWidth * kHeight) return;
        const auto player = seat;
        if (views == 1) seat = 0;
        if (seat >= views) return;
        std::vector<uint32_t> copy(pixels.begin(), pixels.end());
        std::lock_guard guard(frame_lock_);
        if (pending_.views != views) {
            pending_ = {};
            ready_.clear();
        }
        pending_.views = views;
        if (frame < pending_.frame || (!ready_.empty() && frame <= ready_.back().frame)) return;
        if (frame != pending_.frame) {
            pending_.frame = frame;
            pending_.mask = 0;
        }
        pending_.pixels[seat].swap(copy);
        pending_.controls[seat] = controls;
        pending_.seats[seat] = player;
        pending_.fighters[seat] = fighter;
        pending_.solo = solo;
        pending_.mask |= 1u << seat;
        if (pending_.mask == (1u << views) - 1) {
            if (ready_.size() == kMaxPictures) ready_.pop_front();
            ready_.push_back(std::move(pending_));
            pending_ = {};
            pending_.views = views;
            pending_.frame = frame + 1;
        }
    }

    void direct_picture(std::size_t seat, uint64_t frame, std::span<const uint32_t> pixels,
                        std::size_t views, LiveControls controls, LiveFighter fighter) {
        if (!running() || views < 2 || views > kSeats || seat >= views || pixels.size() != kWidth * kHeight) return;
        std::lock_guard guard(frame_lock_);
        direct_.views = views;
        direct_.pixels[seat].assign(pixels.begin(), pixels.end());
        direct_.controls[seat] = controls;
        direct_.seats[seat] = seat;
        direct_.fighters[seat] = fighter;
        direct_.mask |= 1u << seat;
        if (seat == 0 && direct_.mask == (1u << views) - 1) {
            direct_.frame = frame;
            if (ready_.size() == kMaxPictures) ready_.pop_front();
            ready_.push_back(direct_);
        }
    }

    void audio(std::span<const int32_t> effects, std::span<const int32_t> music) {
        if (!running()) return;
        std::lock_guard guard(audio_lock_);
        for (std::size_t i = 0; i < effects.size(); ++i) audio_.push_back({effects[i], music[i]});
        constexpr std::size_t limit = 2 * kAudioRate / 5;
        while (audio_.size() > limit) audio_.pop_front();
    }

    void voice(std::size_t seat, std::span<const int16_t> mono) {
        if (!running() || seat >= kSeats || mono.size() != kVoiceRate / 50) return;
        std::lock_guard guard(audio_lock_);
        if (mix_.room_voice) append_voice(voice_[seat], mono, kUnityGain);
    }

    void microphone(std::span<const int16_t> mono, int level) {
        if (!running() || mono.size() != kVoiceRate / 50) return;
        int gain = kUnityGain;
        if (level > 0) {
            constexpr int target_level = 3000;
            gain = std::clamp(target_level * kUnityGain / level, kUnityGain, 12 * kUnityGain);
        }
        const int peak = std::accumulate(mono.begin(), mono.end(), 1, [](int highest, int sample) {
            return std::max(highest, std::abs(sample));
        });
        gain = std::min(gain, 27000 * kUnityGain / peak);
        std::lock_guard guard(audio_lock_);
        if (mix_.microphone) append_voice(microphone_, mono, gain);
    }

    void clear_room_voice() {
        std::lock_guard guard(audio_lock_);
        microphone_.clear();
        for (auto& channel : voice_) channel.clear();
    }

private:
    struct WindowPicture {
        std::vector<uint32_t> pixels;
        int width, height;
    };
    using Bytes = std::vector<uint8_t>;
    using Clock = std::chrono::steady_clock;
    // The game produces frames in groups of one or two refreshes per video frame.
    static constexpr std::size_t kMaxPictures = 7;
    static constexpr std::size_t kAudioSamples = 2 * kAudioRate / kRate;
    static constexpr int kVoiceRate = 48000;
    static constexpr int kUnityGain = 256;

    static void append_voice(std::deque<int16_t>& channel, std::span<const int16_t> mono, int gain) {
        // Opus and the microphone both supply 20 ms at 48 kHz. Convert to
        // the encoder's rate without changing the duration of each packet.
        for (int i = 0; i < kAudioRate / 50; ++i) {
            const int position = i * kVoiceRate;
            const auto sample = static_cast<std::size_t>(position / kAudioRate);
            const int fraction = position % kAudioRate;
            const int left = mono[sample], right = mono[std::min(sample + 1, mono.size() - 1)];
            const int sample_at_rate = (left * (kAudioRate - fraction) + right * fraction) / kAudioRate;
            channel.push_back(static_cast<int16_t>(sample_at_rate * gain / kUnityGain));
        }
        while (channel.size() > kAudioRate / 8) channel.pop_front();
    }

    struct Pictures {
        uint64_t frame = 0;
        unsigned mask = 0;
        std::size_t views = 0;
        bool solo = false;
        std::array<std::vector<uint32_t>, kSeats> pixels;
        std::array<LiveControls, kSeats> controls{};
        std::array<std::size_t, kSeats> seats{};
        std::array<LiveFighter, kSeats> fighters{};
    };

    static void big(Bytes& out, uint64_t value, unsigned bytes) {
        while (bytes) out.push_back(static_cast<uint8_t>(value >> (8 * --bytes)));
    }
    static void tag(Bytes& out, uint32_t id, uint64_t size) {
        const unsigned id_size = id > 0xffffff ? 4 : id > 0xffff ? 3 : id > 0xff ? 2 : 1;
        big(out, id, id_size);
        unsigned length = 1;
        while (size >= (uint64_t{1} << (7 * length)) - 1) ++length;
        big(out, (uint64_t{1} << (7 * length)) | size, length);
    }
    static Bytes element(uint32_t id, Bytes value) {
        Bytes out;
        tag(out, id, value.size());
        out.insert(out.end(), value.begin(), value.end());
        return out;
    }
    static Bytes number(uint32_t id, uint64_t value) {
        unsigned size = 1;
        for (uint64_t n = value; n > 255; n >>= 8) ++size;
        Bytes bytes;
        big(bytes, value, size);
        return element(id, std::move(bytes));
    }
    static Bytes string(uint32_t id, std::string_view value) {
        return element(id, Bytes(value.begin(), value.end()));
    }
    static Bytes append(std::initializer_list<Bytes> parts) {
        Bytes out;
        for (const auto& part : parts) out.insert(out.end(), part.begin(), part.end());
        return out;
    }
    static Bytes header(Output size) {
        // Streaming Matroska: one pipe carries raw BGRA and stereo PCM on the same clock.
        const auto video = element(0xae, append({number(0xd7, 1), number(0x73c5, 1), number(0x83, 1),
            string(0x86, "V_UNCOMPRESSED"), number(0x23e383, 1000000000 / kRate),
            element(0xe0, append({number(0xb0, size.width), number(0xba, size.height), string(0x2eb524, "BGRA")}))}));
        Bytes rate;
        const double hz = kAudioRate;
        uint64_t bits;
        std::memcpy(&bits, &hz, sizeof(bits));
        big(rate, bits, 8);
        const auto audio = element(0xae, append({number(0xd7, 2), number(0x73c5, 2), number(0x83, 2),
            string(0x86, "A_PCM/INT/LIT"), element(0xe1, append({element(0xb5, std::move(rate)), number(0x9f, 2), number(0x6264, 16)}))}));
        return append({element(0x1a45dfa3, append({string(0x4282, "matroska"), number(0x4287, 4), number(0x4285, 2)})),
            {0x18, 0x53, 0x80, 0x67, 0x01, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
            element(0x1549a966, append({number(0x2ad7b1, 1000000), string(0x4d80, "Spikeout"), string(0x5741, "Spikeout")})),
            element(0x1654ae6b, append({video, audio}))});
    }

    static bool write(SDL_IOStream* io, std::stop_token stop, const void* data, std::size_t size) {
        const auto until = Clock::now() + std::chrono::seconds(3);
        auto* bytes = static_cast<const uint8_t*>(data);
        while (size && !stop.stop_requested() && Clock::now() < until) {
            const auto sent = SDL_WriteIO(io, bytes, size);
            if (!sent) {
                if (SDL_GetIOStatus(io) != SDL_IO_STATUS_NOT_READY) return false;
#ifndef _WIN32
                const int fd = static_cast<int>(SDL_GetNumberProperty(SDL_GetIOProperties(io),
                    SDL_PROP_IOSTREAM_FILE_DESCRIPTOR_NUMBER, -1));
                if (fd >= 0) {
                    pollfd ready{fd, POLLOUT, 0};
                    ::poll(&ready, 1, 10);
                } else
#endif
                    std::this_thread::yield();
            }
            size -= sent;
            bytes += sent;
        }
        return size == 0;
    }

    static SDL_Process* encoder(const std::string& destination, LiveQuality quality) {
        const auto preset = output(quality);
        std::vector<std::string> args{
            "ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "quiet", "-progress", "pipe:1",
            "-stats_period", "0.5", "-probesize", "32", "-analyzeduration", "0", "-f", "matroska", "-i", "pipe:0",
            "-map", "0:v", "-map", "0:a", "-vf", "setsar=1,fps=30",
            "-pix_fmt", "yuv420p", "-c:v",
#ifdef __APPLE__
            "h264_videotoolbox", "-allow_sw", "0",
#else
            "libx264", "-preset", "veryfast", "-tune", "zerolatency",
#endif
            "-b:v", preset.bitrate, "-g", "60", "-bf", "0", "-c:a", "aac", "-b:a", "128k",
            "-flvflags", "no_duration_filesize", "-f", "flv", destination
        };
        std::vector<std::string> programs;
#if defined(__APPLE__) || defined(_WIN32) || defined(__linux__)
        const auto bundled = [&](const std::string& path) {
            SDL_PathInfo info{};
            if (SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_FILE) programs.push_back(path);
        };
#endif
#ifdef __APPLE__
        // SDL returns Contents/Resources for a Mac app and the executable's directory for a loose build.
        if (const char* base = SDL_GetBasePath()) {
            bundled(std::string(base) + "../MacOS/ffmpeg");
            if (programs.empty()) bundled(std::string(base) + "ffmpeg");
        }
#elif defined(_WIN32)
        if (const char* base = SDL_GetBasePath()) bundled(std::string(base) + "ffmpeg.exe");
#elif defined(__linux__)
        if (const char* base = SDL_GetBasePath()) bundled(std::string(base) + "ffmpeg");
#endif
        if (programs.empty()) {
            programs.emplace_back("ffmpeg");
#ifdef __APPLE__
            programs.insert(programs.end(), {"/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg"});
#endif
        }
        auto* environment = SDL_CreateEnvironment(true);
        if (environment) SDL_UnsetEnvironmentVariable(environment, "FFREPORT");
        const auto props = SDL_CreateProperties();
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
        if (environment) SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, environment);
#ifdef _WIN32
        SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
#endif
        SDL_Process* process = nullptr;
        for (const auto& program : programs) {
            args[0] = program;
            std::vector<const char*> argv;
            for (const auto& arg : args) argv.push_back(arg.c_str());
            argv.push_back(nullptr);
            SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
            process = SDL_CreateProcessWithProperties(props);
            if (process) break;
        }
        SDL_DestroyProperties(props);
        if (environment) SDL_DestroyEnvironment(environment);
        return process;
    }

    void run(std::stop_token stop, const std::string& destination, LiveQuality quality,
             const std::filesystem::path& art_directory, LiveArtProfiles art_options) {
        auto art = std::make_shared<LiveArt>(art_directory, art_options);
        SDL_Process* process = encoder(destination, quality);
        bool okay = process != nullptr;
        if (process) {
            SDL_IOStream* input = SDL_GetProcessInput(process);
            SDL_IOStream* progress = SDL_GetProcessOutput(process);
            const auto size = output(quality);
            const auto headers = header(size);
            okay = input && write(input, stop, headers.data(), headers.size());
            auto due = Clock::now();
            Pictures current;
            std::vector<uint32_t> video(static_cast<std::size_t>(size.width) * size.height, 0xff000000);
            using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
            Surface final(SDL_CreateSurfaceFrom(size.width, size.height, SDL_PIXELFORMAT_ARGB8888, video.data(), 4 * size.width), SDL_DestroySurface);
            if (!final) okay = false;
            std::shared_ptr<const std::vector<ui::HudPixel>> hud, previous_hud;

            const auto make_slate = [](const char* message, float x) {
                Surface slate(SDL_CreateSurface(320, 180, SDL_PIXELFORMAT_ARGB8888), SDL_DestroySurface);
                if (slate) {
                    SDL_FillSurfaceRect(slate.get(), nullptr, 0xff101521);
                    if (auto* renderer = SDL_CreateSoftwareRenderer(slate.get())) {
                        SDL_SetRenderDrawColor(renderer, 240, 242, 248, 255);
                        SDL_RenderDebugText(renderer, x, 86, message);
                        SDL_RenderPresent(renderer);
                        SDL_DestroyRenderer(renderer);
                    }
                }
                return slate;
            };
            auto slate = make_slate("Please wait...", 104);
            auto privacy_slate = make_slate("Editing settings", 96);
            std::shared_ptr<const WindowPicture> previous_window;
            Scene previous_scene = Scene::waiting;
            bool previous_joystick = false;
            std::size_t picture_generation = 0;
            std::shared_ptr<const LiveMusicSamples> track, fading_track;
            std::size_t music_pos = 0, fading_pos = 0;
            int fade_samples = 0;
            std::array<int16_t, kAudioSamples> sound;
            int game_gain = kUnityGain;
            int duck_hold = 0;
            uint64_t ticks = 0;
            while (okay && !stop.stop_requested() && !SDL_WaitProcess(process, false, nullptr)) {
                // Drain the child's progress pipe, keeping FFmpeg's diagnostic output private.
                char report[4096];
                if (progress) {
                    const auto count = SDL_ReadIO(progress, report, sizeof(report));
                    if (ticks && count && state() == State::connecting)
                        state_ = State::streaming;
                }
                if (Clock::now() < due) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    continue;
                }
                bool updated = ticks == 0;
                std::shared_ptr<LiveArt> replacement_art;
                std::shared_ptr<const WindowPicture> window;
                Scene scene;
                const bool joystick = joystick_;
                {
                    std::lock_guard guard(frame_lock_);
                    scene = scene_;
                    window = window_;
                    hud = hud_;
                    if (picture_generation != picture_generation_) {
                        current = {};
                        picture_generation = picture_generation_;
                        updated = true;
                    }
                    if (!ready_.empty()) {
                        current = std::move(ready_.front());
                        ready_.pop_front();
                        updated = true;
                    }
                    replacement_art = std::move(new_art_);
                }
                const bool art_replaced = static_cast<bool>(replacement_art);
                if (art_replaced) art.swap(replacement_art);
                if (!updated) ++repeated_;
                std::array<LiveArt::Tile, kSeats> tiles{};
                std::size_t decorated = 0;
                if (current.views > 2) {
                    decorated = kSeats;
                    for (std::size_t seat = 0; seat < decorated; ++seat) {
                        const auto rail = side_viewport(size, current.views, seat);
                        const auto fighter = seat < current.views ? current.fighters[seat] : LiveFighter::empty_side;
                        tiles[seat] = {fighter, rail.y, rail.h, seat % 2 == 0, seat};
                    }
                } else if (current.solo && current.views == 1) {
                    decorated = 2;
                    tiles[0] = {LiveFighter::solo_left, 0, size.height, true, 0};
                    tiles[1] = {LiveFighter::solo_right, 0, size.height, false, 0};
                }
                const uint64_t ms = ticks * 1000 / kRate;
                const bool art_changed = art->advance({tiles.data(), decorated}, ms);
                if (updated || hud != previous_hud || art_changed || art_replaced || current.views == 3 ||
                    window != previous_window || scene != previous_scene || joystick != previous_joystick) {
                    SDL_FillSurfaceRect(final.get(), nullptr, 0xff000000);
                    if (scene == Scene::game && current.views > 0) {
                        for (std::size_t seat = 0; seat < current.views && okay; ++seat) {
                            std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> source(
                                SDL_CreateSurfaceFrom(kWidth, kHeight, SDL_PIXELFORMAT_ARGB8888,
                                                      current.pixels[seat].data(), kWidth * sizeof(uint32_t)),
                                SDL_DestroySurface);
                            const auto rect = viewport(size, current.views, seat);
                            okay = source && SDL_BlitSurfaceScaled(source.get(), nullptr, final.get(), &rect, SDL_SCALEMODE_LINEAR);
                        }
                        if (!okay) break;
                        const int margin = viewport(size, current.views, 0).x;
                        const SDL_Rect picture{margin, 0, size.width - 2 * margin, size.height};
                        if (decorated)
                            art->draw(final.get(), picture, ui::kBroadcastBrandFooterAt720 * size.height / 720,
                                     ui::kBroadcastNameHeaderAt720 * size.height / 720);
                        if (current.views == 3) art->draw_empty_seat(final.get(), viewport(size, 3, 3), ms);
                        if (hud) for (const auto& pixel : *hud) {
                            auto& background = video[pixel.index];
                            const unsigned inverse = 255 - (pixel.argb >> 24);
                            uint32_t mixed = pixel.argb & 0xffffff;
                            for (unsigned shift : {0u, 8u, 16u})
                                mixed += (((background >> shift & 255) * inverse + 127) / 255) << shift;
                            background = mixed | 0xff000000;
                        }
                        for (std::size_t seat = 0; joystick && seat < current.views; ++seat) {
                            const auto view = viewport(size, current.views, seat);
                            const auto box = live_control_box(view.x, view.y, view.w, view.h, current.views > 1 || current.solo);
                            draw_live_controls(video, size.width, box, current.seats[seat], current.controls[seat]);
                        }
                    } else if (window && (scene == Scene::menu || scene == Scene::wide)) {
                        Surface source(SDL_CreateSurfaceFrom(window->width, window->height, SDL_PIXELFORMAT_ARGB8888,
                            const_cast<uint32_t*>(window->pixels.data()), 4 * window->width), SDL_DestroySurface);
                        const auto view = live_art_fit(window->width, window->height, {0, 0, size.width, size.height});
                        okay = source && SDL_BlitSurfaceScaled(source.get(), nullptr, final.get(), &view, SDL_SCALEMODE_LINEAR);
                        if (scene == Scene::wide && joystick && current.views == 1) {
                            const auto box = live_control_box(view.x, view.y, view.w, view.h, false);
                            draw_live_controls(video, size.width, box, current.seats[0], current.controls[0]);
                        }
                    } else {
                        const auto& placeholder = scene == Scene::privacy ? privacy_slate : slate;
                        const SDL_Rect box{0, 0, size.width, size.height};
                        if (placeholder) okay = SDL_BlitSurfaceScaled(placeholder.get(), nullptr, final.get(), &box, SDL_SCALEMODE_LINEAR);
                    }
                    previous_window = window;
                    previous_scene = scene;
                    previous_joystick = joystick;
                    previous_hud = hud;
                }
                {
                    std::lock_guard guard(audio_lock_);
                    const auto wanted_track = mix_.music == LiveMusic::custom ? track_ : nullptr;
                    if (wanted_track != track) {
                        fading_track = std::move(track);
                        fading_pos = music_pos;
                        track = wanted_track;
                        music_pos = 0;
                        fade_samples = kAudioRate / 10;
                    }
                    constexpr int mono_samples = kAudioSamples / 2;
                    const int mic_samples = std::min(mono_samples, static_cast<int>(microphone_.size()));
                    int mic_level = 0;
                    for (int i = 0; i < mic_samples; ++i) mic_level += std::abs(static_cast<int>(microphone_[i]));
                    if (mic_level >= 450 * mono_samples) duck_hold = 4;
                    // Lower the game only in the broadcast while the host speaks,
                    // ramping both ways to avoid a click or abrupt level change.
                    const int next_game_gain = duck_hold ? 96 : std::min(kUnityGain, game_gain + 12);
                    if (duck_hold) --duck_hold;
                    for (int i = 0; i < mono_samples; ++i) {
                        int voice = 0;
                        for (auto& channel : voice_) {
                            if (channel.empty()) continue;
                            voice += channel.front();
                            channel.pop_front();
                        }
                        int mic = 0;
                        if (i < mic_samples) {
                            mic = microphone_.front();
                            microphone_.pop_front();
                        }
                        const int gain = game_gain + (next_game_gain - game_gain) * (i + 1) / mono_samples;
                        for (int c = 2 * i; c < 2 * i + 2; ++c) {
                            std::array<int32_t, 2> game{};
                            if (!audio_.empty()) {
                                game = audio_.front();
                                audio_.pop_front();
                            }
                            int music = mix_.music == LiveMusic::original ? game[1] : 0;
                            constexpr int fade_length = kAudioRate / 10;
                            if (track) {
                                music += ((*track)[music_pos] * mix_.music_volume / 100) * (fade_length - fade_samples) / fade_length;
                                music_pos = (music_pos + 1) % track->size();
                            }
                            if (fading_track && fade_samples) {
                                music += ((*fading_track)[fading_pos] * mix_.music_volume / 100) * fade_samples / fade_length;
                                fading_pos = (fading_pos + 1) % fading_track->size();
                            }
                            const int effects = mix_.effects ? game[0] * mix_.effects_volume / 100 : 0;
                            const int mixed = (effects + music) * gain / kUnityGain + voice * 3 / 4 + mic;
                            sound[c] = static_cast<int16_t>(std::clamp(mixed, -32768, 32767));
                        }
                        if (fade_samples && !--fade_samples) fading_track.reset();
                    }
                    game_gain = next_game_gain;
                }
                const auto timestamp = number(0xe7, (ticks * 1000 + kRate / 2) / kRate);
                const auto block = [](uint8_t track, std::size_t size) {
                    Bytes out;
                    tag(out, 0xa3, size + 4);
                    out.insert(out.end(), {track, 0, 0, 0x80});
                    return out;
                };
                const auto video_block = block(0x81, video.size() * sizeof(uint32_t));
                const auto audio_block = block(0x82, sizeof(sound));
                Bytes cluster;
                tag(cluster, 0x1f43b675, timestamp.size() + video_block.size() + video.size() * sizeof(uint32_t) +
                    audio_block.size() + sizeof(sound));
                cluster.insert(cluster.end(), timestamp.begin(), timestamp.end());
                cluster.insert(cluster.end(), video_block.begin(), video_block.end());
                okay = write(input, stop, cluster.data(), cluster.size()) &&
                    write(input, stop, video.data(), video.size() * sizeof(uint32_t)) &&
                    write(input, stop, audio_block.data(), audio_block.size()) &&
                    write(input, stop, sound.data(), sizeof(sound));
                ++ticks;
                const auto step = std::chrono::microseconds(1000000 / kRate);
                due = std::max(due + step, Clock::now() - step);
            }
            if (input) SDL_CloseIO(input);
            const auto until = Clock::now() + std::chrono::seconds(2);
            while (!SDL_WaitProcess(process, false, nullptr) && Clock::now() < until) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            if (!SDL_WaitProcess(process, false, nullptr)) {
                SDL_KillProcess(process, true);
                SDL_WaitProcess(process, true, nullptr);
            }
            SDL_DestroyProcess(process);
        }
        capture_ = false;
        state_ = stop.stop_requested() ? State::idle : State::failed;
    }

    std::atomic<State> state_{State::idle};
    std::atomic<bool> capture_{false};
    std::atomic<uint64_t> repeated_{0};
    std::mutex frame_lock_, audio_lock_;
    Pictures pending_, direct_;
    std::shared_ptr<const std::vector<ui::HudPixel>> hud_;
    std::deque<Pictures> ready_;
    std::deque<std::array<int32_t, 2>> audio_;
    LiveMix mix_;
    std::shared_ptr<const LiveMusicSamples> track_;
    std::atomic<bool> joystick_{true};
    Scene scene_ = Scene::game;
    std::size_t picture_generation_ = 0;
    std::shared_ptr<const WindowPicture> window_;
    std::shared_ptr<LiveArt> new_art_;
    std::deque<int16_t> microphone_;
    std::array<std::deque<int16_t>, kSeats> voice_;
    std::jthread worker_;
};

} // namespace tools
