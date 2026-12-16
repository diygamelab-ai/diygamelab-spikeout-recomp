#pragma once

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cstdlib>
#include <unistd.h>
#endif

namespace tools {

enum class LiveQuality { p720, p1080, p1440, p2160 };
enum class LiveMusic { original, muted, custom };
struct LiveMix {
    bool effects = true, room_voice = false, microphone = false;
    int effects_volume = 100, music_volume = 50;
    LiveMusic music = LiveMusic::original;
    bool operator==(const LiveMix&) const = default;
};
inline constexpr std::array kLiveMusicLabels{"Original", "Off", "Custom"};
inline constexpr std::array kLiveQualities{"720p", "1080p", "1440p", "2160p"};

struct LiveSettings {
    std::string url, key, watch_url;
    LiveQuality quality = LiveQuality::p720;

    LiveMix mix;
    bool wide = false, joystick = true;
    std::string music_file;

    bool needs_reentry = false; // this file came from a build with platform-specific encryption

    static LiveSettings read(const std::filesystem::path& file) {
        LiveSettings result;
        std::ifstream input(file, std::ios::binary);
        if (!input) return result;
        std::array<char, 32769> bytes{};
        input.read(bytes.data(), bytes.size());
        if (input.bad() || input.gcount() == static_cast<std::streamsize>(bytes.size())) return result;
        std::string_view rest(bytes.data(), static_cast<std::size_t>(input.gcount()));
        if (rest.starts_with(kOldMagic)) {
            result.needs_reentry = true;
            return result;
        }
        if (rest.starts_with("\xef\xbb\xbf")) rest.remove_prefix(3);
        while (!rest.empty()) {
            const auto end = rest.find('\n');
            const auto line = trim(rest.substr(0, end));
            if (end == rest.npos) rest = {}; else rest.remove_prefix(end + 1);
            const auto equals = line.find('=');
            if (equals == line.npos || line.starts_with('#') || line.starts_with(';')) continue;
            const auto name = trim(line.substr(0, equals)), value = trim(line.substr(equals + 1));
            if (name == "stream_url") result.url = value;
            if (name == "stream_key") result.key = value;
            if (name == "watch_url") result.watch_url = value;
            if (name == "live_wide") result.wide = value == "1";
            if (name == "live_joystick") result.joystick = value != "0";
            if (name == "live_effects") result.mix.effects = value != "0";
            if (name == "live_room_voice") result.mix.room_voice = value == "1";
            if (name == "live_microphone") result.mix.microphone = value == "1";
            if (name == "live_effects_volume") result.mix.effects_volume = percent(value, 100, 200);
            if (name == "live_music_volume") result.mix.music_volume = percent(value, 50, 100);
            if (name == "live_music") {
                if (value == "muted") result.mix.music = LiveMusic::muted;
                if (value == "custom") result.mix.music = LiveMusic::custom;
            }
            if (name == "live_music_file") result.music_file = value;
            if (name == "stream_quality")
                for (std::size_t q = 0; q < kLiveQualities.size(); ++q)
                    if (value == kLiveQualities[q]) result.quality = static_cast<LiveQuality>(q);
        }
        return result;
    }

    bool save(const std::filesystem::path& path) {
        for (const auto* field : {&url, &key, &watch_url, &music_file})
            if (field->find_first_of("\r\n") != std::string::npos) return false;
        if (!back_up_encrypted(path)) return false;
        const auto text = "stream_url = " + url + "\nstream_key = " + key + "\nwatch_url = " + watch_url +
                          "\nstream_quality = " + kLiveQualities[static_cast<std::size_t>(quality)] +
                          "\nlive_wide = " + std::to_string(wide) +
                          "\nlive_joystick = " + std::to_string(joystick) +
                          "\nlive_effects = " + std::to_string(mix.effects) +
                          "\nlive_room_voice = " + std::to_string(mix.room_voice) +
                          "\nlive_microphone = " + std::to_string(mix.microphone) +
                          "\nlive_effects_volume = " + std::to_string(mix.effects_volume) +
                          "\nlive_music_volume = " + std::to_string(mix.music_volume) +
                          "\nlive_music = " + (mix.music == LiveMusic::custom ? "custom" : mix.music == LiveMusic::muted ? "muted" : "original") +
                          "\nlive_music_file = " + music_file + "\n";
        if (!replace_file(path, text)) return false;
        needs_reentry = false;
        return true;
    }

    // Clear the used link in memory immediately and persist the other fields as they are.
    bool clear_watching_link(const std::filesystem::path& path) {
        if (watch_url.empty()) return true;
        watch_url.clear();
        return save(path);
    }

    bool valid_url() const {
        return url.starts_with("rtmps://") && url.size() > 8 && url[8] != '/' && url[8] != '?' &&
               std::all_of(url.begin(), url.end(), [](unsigned char c) { return c >= 33 && c <= 126 && c != '#'; });
    }

    bool valid_key() const {
        return !key.empty() && key.size() <= 256 && std::all_of(key.begin(), key.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        });
    }

    std::string destination() const {
        if (!valid_url() || !valid_key()) return {};
        const auto query = url.find('?');
        std::string path = url.substr(0, query);
        if (path.size() <= 8 || path[8] == '/') return {};
        if (path.back() != '/') path += '/';
        path += key;
        if (query != url.npos) path += url.substr(query);
        return path;
    }

private:
    static int percent(std::string_view value, int fallback, int maximum) {
        if (value.empty() || value.size() > 3) return fallback;
        int n = 0;
        for (char c : value) {
            if (c < '0' || c > '9') return fallback;
            n = n * 10 + c - '0';
        }
        return std::clamp(n, 0, maximum);
    }

    static constexpr std::string_view kOldMagic = "DIYGLIVE1\n";

    // Preserve encrypted settings for the earlier build without opening the system credential store.
    static bool back_up_encrypted(const std::filesystem::path& path) {
        std::error_code ec;
        const bool exists = std::filesystem::exists(path, ec);
        if (ec || !exists) return !ec;
        std::ifstream in(path, std::ios::binary);
        if (!in) return false;
        std::array<char, kOldMagic.size()> prefix{};
        in.read(prefix.data(), prefix.size());
        if (in.bad()) return false;
        if (std::string_view(prefix.data(), static_cast<std::size_t>(in.gcount())) != kOldMagic) return true;
        in.close();
        for (unsigned n = 0; n < 100; ++n) {
            auto backup = path;
            backup += n ? ".encrypted-backup-" + std::to_string(n) : ".encrypted-backup";
            if (std::filesystem::copy_file(path, backup, ec)) return true;
            if (ec != std::errc::file_exists) return false;
        }
        return false;
    }

    static bool replace_file(const std::filesystem::path& path, const std::string& text) {
#ifdef _WIN32
        auto temporary = path;
        temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.close();
        if (out && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return true;
        DeleteFileW(temporary.c_str());
#else
        auto temporary = path.string() + ".XXXXXX";
        const int fd = mkstemp(temporary.data());
        if (fd < 0) return false;
        const auto written = write(fd, text.data(), text.size());
        const bool ready = written >= 0 && static_cast<std::size_t>(written) == text.size() && fsync(fd) == 0;
        const bool closed = close(fd) == 0;
        if (ready && closed && ::rename(temporary.c_str(), path.c_str()) == 0) return true;
        unlink(temporary.c_str());
#endif
        return false;
    }

    static std::string_view trim(std::string_view value) {
        const auto left = value.find_first_not_of(" \t\r");
        if (left == value.npos) return {};
        return value.substr(left, value.find_last_not_of(" \t\r") - left + 1);
    }
};

} // namespace tools
