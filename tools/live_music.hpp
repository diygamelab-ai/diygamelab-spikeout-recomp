#pragma once

#include <SDL3/SDL.h>
#include <minimp3.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

namespace tools {

using LiveMusicSamples = std::vector<int16_t>;

inline std::shared_ptr<const LiveMusicSamples> load_live_music(const std::filesystem::path& file, int rate) {
    // Bound both file size and the decoded stereo loop.
    constexpr auto max_bytes = 128u * 1024u * 1024u;
    using Stream = std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)>;
    Stream stream(nullptr, SDL_DestroyAudioStream);
    const SDL_AudioSpec output{SDL_AUDIO_S16, 2, rate};
    const auto append = [&](SDL_AudioSpec input, const void* data, int bytes) {
        if (!stream) stream.reset(SDL_CreateAudioStream(&input, &output));
        return stream && SDL_SetAudioStreamFormat(stream.get(), &input, nullptr) &&
               SDL_PutAudioStreamData(stream.get(), data, bytes) &&
               SDL_GetAudioStreamAvailable(stream.get()) <= static_cast<int>(max_bytes);
    };
    std::error_code ec;
    const auto length = std::filesystem::file_size(file, ec);
    if (ec || !length || length > max_bytes) return {};
    auto extension = file.extension().string();
    for (auto& c : extension) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    if (extension == ".wav") {
        SDL_AudioSpec input{};
        uint8_t* data = nullptr;
        uint32_t bytes = 0;
        const auto path = file.u8string();
        if (!SDL_LoadWAV(reinterpret_cast<const char*>(path.c_str()), &input, &data, &bytes)) return {};
        const bool okay = bytes <= max_bytes && append(input, data, static_cast<int>(bytes));
        SDL_free(data);
        if (!okay) return {};
    } else if (extension == ".mp3") {
        std::vector<uint8_t> bytes(static_cast<std::size_t>(length));
        std::ifstream input(file, std::ios::binary);
        if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) return {};
        mp3dec_t decoder{};
        mp3dec_init(&decoder);
        int16_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
        for (std::size_t pos = 0; pos < bytes.size();) {
            mp3dec_frame_info_t info{};
            const int frames = mp3dec_decode_frame(&decoder, bytes.data() + pos, static_cast<int>(bytes.size() - pos), pcm, &info);
            if (info.frame_bytes <= 0) break;
            pos += static_cast<std::size_t>(info.frame_bytes);
            if (frames && (info.layer != 3 || !append({SDL_AUDIO_S16, info.channels, info.hz}, pcm,
                                                        frames * info.channels * 2))) return {};
        }
    } else return {};
    if (!stream || !SDL_FlushAudioStream(stream.get())) return {};
    const auto bytes = SDL_GetAudioStreamAvailable(stream.get());
    if (bytes <= 0 || bytes > static_cast<int>(max_bytes) || bytes % 4) return {};
    auto decoded = std::make_shared<LiveMusicSamples>(static_cast<std::size_t>(bytes) / 2);
    if (SDL_GetAudioStreamData(stream.get(), decoded->data(), bytes) != bytes) return {};
    return decoded;
}

} // namespace tools
