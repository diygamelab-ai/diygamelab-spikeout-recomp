#pragma once

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include "live_art_options.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tools {

// The arcade's character numbers, independent of the cabinet/seat number.
enum class LiveFighter : uint8_t { spike, white, linda, tenshin, empty_seat, empty_side, solo_left, solo_right, none = 0xff };

inline void create_live_art_folders(const std::filesystem::path& root) {
    for (const char* fighter : kLiveArtFolders) {
        std::error_code error;
        std::filesystem::create_directories(root / fighter, error);
    }
}

inline SDL_Rect live_art_fit(int width, int height, SDL_Rect slot) {
    if (width <= 0 || height <= 0 || slot.w <= 0 || slot.h <= 0) return {};
    int w = slot.w, h = slot.h;
    if (int64_t(width) * slot.h > int64_t(height) * slot.w)
        h = std::max(1, static_cast<int>(int64_t(height) * w / width));
    else
        w = std::max(1, static_cast<int>(int64_t(width) * h / height));
    return {slot.x + (slot.w - w) / 2, slot.y + (slot.h - h) / 2, w, h};
}

class LiveArt {
public:
    struct Tile {
        LiveFighter fighter = LiveFighter::none;
        int y = 0, height = 0;
        bool left = false;
        std::size_t seat = 0;
        bool operator==(const Tile&) const = default;
    };

    explicit LiveArt(const std::filesystem::path& directory, LiveArtOptions options = {}) {
        if (directory.empty()) return;
        LiveArtProfiles profiles;
        profiles.fill(options);
        load(directory, profiles);
    }

    LiveArt(const std::filesystem::path& directory, const LiveArtProfiles& profiles) {
        if (!directory.empty()) load(directory, profiles);
    }

private:
    void load(const std::filesystem::path& directory, const LiveArtProfiles& profiles) {
        for (std::size_t i = 0; i < media_.size(); ++i) {
            const auto options = profiles[i];
            const bool gif = options.mode == LiveArtMode::gif;
            const std::string extension = gif ? ".gif" : ".png";
            const auto hold_ms = static_cast<uint64_t>(std::clamp(options.seconds, 1, 60)) * 1000;
            const std::string name = kLiveArtFolders[i];
            auto& clip = media_[i];
            std::size_t memory_left = 96 * 1024 * 1024; // decoded image cache, per role
            for (const auto& path : files(directory / name, name + extension, extension)) {
                if (gif) {
                    clip = load_gif(path, memory_left);
                } else if (auto picture = load_png(path)) {
                    const auto bytes = surface_bytes(*picture);
                    if (bytes <= memory_left) {
                        memory_left -= bytes;
                        clip.push(std::move(picture), hold_ms);
                    }
                }
                if (!clip.frames.empty() && options.mode != LiveArtMode::slideshow) break;
            }
        }
    }

public:
    bool advance(std::span<const Tile> tiles, uint64_t ms) {
        for (const auto& tile : tiles) {
            auto& start = started_[static_cast<uint8_t>(tile.fighter)];
            if (!start || *start > ms) start = ms;
        }
        bool changed = active_.size() != tiles.size();
        active_.resize(tiles.size());
        for (std::size_t i = 0; i < tiles.size(); ++i) {
            auto& item = active_[i];
            if (item.tile != tiles[i] || ms < item.since) {
                item.tile = tiles[i];
                item.since = std::min(ms, started_[static_cast<uint8_t>(tiles[i].fighter)].value_or(ms));
                changed = true;
            }
            const auto index = static_cast<std::size_t>(tiles[i].fighter);
            SDL_Surface* picture = index < media_.size() ? media_[index].at(ms - item.since) : nullptr;
            if (item.picture != picture) changed = true;
            item.picture = picture;
        }
        redraw_ |= changed;
        return changed;
    }

    void draw_empty_seat(SDL_Surface* frame, SDL_Rect slot, uint64_t ms) {
        const auto index = static_cast<uint8_t>(LiveFighter::empty_seat);
        if (!started_[index]) started_[index] = ms;
        auto* picture = media_[index].at(ms - *started_[index]);
        if (!picture) return;
        const auto fit = live_art_fit(picture->w, picture->h, slot);
        if (fit.w && fit.h) SDL_BlitSurfaceScaled(picture, nullptr, frame, &fit, SDL_SCALEMODE_LINEAR);
    }

    void draw(SDL_Surface* frame, SDL_Rect game, int right_footer = 0, int name_header = 0) {
        const int right_x = game.x + game.w;
        const std::array<SDL_Rect, 2> rails{{{0, 0, game.x, frame->h}, {right_x, 0, frame->w - right_x, frame->h}}};
        if (redraw_ || right_footer != footer_ || name_header != header_) {
            footer_ = right_footer;
            header_ = name_header;
            redraw_ = false;
            for (std::size_t side = 0; side < rails.size(); ++side) {
                const auto rail = rails[side];
                if (rail.w <= 0) continue;
                if (!backgrounds_[side])
                    backgrounds_[side].reset(SDL_CreateSurface(rail.w, rail.h, SDL_PIXELFORMAT_ARGB8888));
                if (auto* layer = backgrounds_[side].get()) {
                    SDL_FillSurfaceRect(layer, nullptr, 0xff000000);
                    SDL_SetSurfaceBlendMode(layer, SDL_BLENDMODE_NONE);
                }
            }
            for (const auto& item : active_) {
                auto* portrait = item.picture;
                const auto& tile = item.tile;
                auto* layer = backgrounds_[tile.left ? 0 : 1].get();
                if (!portrait || !layer) continue;
                const int margin_x = std::max(2, layer->w / 25);
                const int margin_y = std::max(2, tile.height / 25);
                const int bottom = tile.left ? tile.y + tile.height :
                    std::min(tile.y + tile.height, frame->h - right_footer);
                const int top = tile.y + name_header + margin_y;
                const auto destination = live_art_fit(portrait->w, portrait->h,
                    {margin_x, top, layer->w - 2 * margin_x, bottom - top - margin_y});
                if (destination.w && destination.h)
                    SDL_BlitSurfaceScaled(portrait, nullptr, layer, &destination, SDL_SCALEMODE_LINEAR);
            }
        }
        for (std::size_t side = 0; side < rails.size(); ++side) {
            if (const auto& cached = backgrounds_[side])
                SDL_BlitSurface(cached.get(), nullptr, frame, &rails[side]);
            else if (rails[side].w > 0)
                SDL_FillSurfaceRect(frame, &rails[side], 0xff000000);
        }
    }

private:
    struct SurfaceDeleter {
        void operator()(SDL_Surface* surface) const { SDL_DestroySurface(surface); }
    };
    using Surface = std::unique_ptr<SDL_Surface, SurfaceDeleter>;
    struct Clip {
        std::vector<Surface> frames;
        std::vector<uint64_t> ends;
        void push(Surface image, uint64_t ms) {
            frames.push_back(std::move(image));
            ends.push_back((ends.empty() ? 0 : ends.back()) + ms);
        }
        SDL_Surface* at(uint64_t ms) const {
            if (frames.empty()) return nullptr;
            const auto frame = std::upper_bound(ends.begin(), ends.end(), ms % ends.back()) - ends.begin();
            return frames[static_cast<std::size_t>(frame)].get();
        }
    };
    struct Active {
        Tile tile;
        uint64_t since = 0;
        SDL_Surface* picture = nullptr; // owned by media_
    };

    static std::vector<std::filesystem::path> files(const std::filesystem::path& folder,
                                                     const std::string& preferred, const std::string& extension) {
        std::vector<std::filesystem::path> paths;
        std::error_code error;
        for (std::filesystem::directory_iterator at(folder, error), end; !error && at != end; at.increment(error)) {
            std::error_code status;
            if (!at->is_regular_file(status)) continue;
            const auto ext = at->path().extension().u8string();
            std::string lower(ext.begin(), ext.end());
            for (char& c : lower) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 'a' - 'A');
            if (lower == extension) paths.push_back(at->path());
        }
        std::sort(paths.begin(), paths.end(), [&](const auto& a, const auto& b) {
            const auto an = a.filename(), bn = b.filename();
            const bool ap = an == preferred, bp = bn == preferred;
            return ap != bp ? ap : an < bn;
        });
        return paths;
    }

    static std::vector<uint8_t> read(const std::filesystem::path& file) {
        std::ifstream in(file, std::ios::binary | std::ios::ate);
        const auto bytes = in.tellg();
        constexpr auto max_file = 32 * 1024 * 1024;
        if (bytes <= 0 || bytes > max_file) return {};
        in.seekg(0);
        std::vector<uint8_t> data(static_cast<std::size_t>(bytes));
        if (!in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(bytes))) return {};
        return data;
    }

    static std::size_t surface_bytes(const SDL_Surface& surface) {
        return static_cast<std::size_t>(surface.pitch) * static_cast<std::size_t>(surface.h);
    }

    static Surface prepare(Surface picture, int max_width, int max_height) {
        if (!picture || picture->w <= 0 || picture->h <= 0 || picture->w > 4096 || picture->h > 4096)
            return {};
        Surface rgba(SDL_ConvertSurface(picture.get(), SDL_PIXELFORMAT_ARGB8888));
        if (!rgba) return {};
        if (rgba->w > max_width || rgba->h > max_height) {
            const auto fit = live_art_fit(rgba->w, rgba->h, {0, 0, max_width, max_height});
            Surface small(SDL_CreateSurface(fit.w, fit.h, SDL_PIXELFORMAT_ARGB8888));
            if (!small || !SDL_SetSurfaceBlendMode(rgba.get(), SDL_BLENDMODE_NONE) ||
                !SDL_BlitSurfaceScaled(rgba.get(), nullptr, small.get(), nullptr, SDL_SCALEMODE_LINEAR))
                return {};
            rgba = std::move(small);
        }
        SDL_SetSurfaceBlendMode(rgba.get(), SDL_BLENDMODE_BLEND);
        return rgba;
    }

    static Surface load_png(const std::filesystem::path& file) {
        const auto png = read(file);
        constexpr uint8_t header[] = {137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82};
        if (png.size() < 24 || !std::equal(std::begin(header), std::end(header), png.begin())) return {};
        const auto dimension = [&](std::size_t at) {
            return (uint32_t(png[at]) << 24) | (uint32_t(png[at + 1]) << 16) |
                   (uint32_t(png[at + 2]) << 8) | png[at + 3];
        };
        if (!dimension(16) || !dimension(20) || dimension(16) > 4096 || dimension(20) > 4096) return {};
        auto* io = SDL_IOFromConstMem(png.data(), png.size());
        return io ? prepare(Surface(SDL_LoadPNG_IO(io, true)), 1024, 1536) : Surface{};
    }

    static Clip load_gif(const std::filesystem::path& file, std::size_t memory_left) {
        const auto data = read(file);
        if (data.size() < 13) return {};
        const unsigned width = data[6] | (unsigned(data[7]) << 8);
        const unsigned height = data[8] | (unsigned(data[9]) << 8);
        if (!width || !height || width > 4096 || height > 4096) return {};
        const auto* signature = reinterpret_cast<const char*>(data.data());
        if (std::string_view(signature, 6) != "GIF87a" && std::string_view(signature, 6) != "GIF89a") return {};
        std::unique_ptr<SDL_IOStream, decltype(&SDL_CloseIO)> io(SDL_IOFromConstMem(data.data(), data.size()), SDL_CloseIO);
        if (!io) return {};
        std::unique_ptr<IMG_AnimationDecoder, decltype(&IMG_CloseAnimationDecoder)> decoder(
            IMG_CreateAnimationDecoder_IO(io.get(), false, "GIF"), IMG_CloseAnimationDecoder);
        if (!decoder) return {};
        Clip clip;
        SDL_Surface* next = nullptr;
        Uint64 delay = 0;
        while (IMG_GetAnimationDecoderFrame(decoder.get(), &next, &delay)) {
            auto image = prepare(Surface(next), 320, 720);
            if (!image || clip.frames.size() >= 2000 || surface_bytes(*image) > memory_left) return {};
            memory_left -= surface_bytes(*image);
            clip.push(std::move(image), delay ? delay : 100);
            next = nullptr;
        }
        return IMG_GetAnimationDecoderStatus(decoder.get()) == IMG_DECODER_STATUS_COMPLETE ? std::move(clip) : Clip{};
    }

    std::array<Clip, kLiveArtFolders.size()> media_{};
    std::array<std::optional<uint64_t>, 256> started_{};
    std::array<Surface, 2> backgrounds_{};
    std::vector<Active> active_;
    int footer_ = 0, header_ = 0;
    bool redraw_ = true;
};

} // namespace tools
