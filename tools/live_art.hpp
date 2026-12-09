#pragma once

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <iterator>
#include <span>
#include <string>
#include <vector>

namespace tools {

// The arcade's character numbers, independent of the cabinet/seat number.
enum class LiveFighter : uint8_t { spike, white, linda, tenshin, none = 0xff };
inline constexpr std::array kLiveFighterFolders{"spike", "white", "linda", "tenshin"};

inline void create_live_art_folders(const std::filesystem::path& root) {
    for (const char* fighter : kLiveFighterFolders) {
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
        bool operator==(const Tile&) const = default;
    };

    explicit LiveArt(const std::filesystem::path& directory) {
        if (directory.empty()) return;
        for (std::size_t i = 0; i < portraits_.size(); ++i) {
            const auto name = std::string(kLiveFighterFolders[i]);
            portraits_[i] = load(directory / name / (name + ".png"));
        }
    }

    void draw(SDL_Surface* frame, SDL_Rect game, std::span<const Tile> tiles, int right_footer = 0) {
        const int left_width = game.x, right_x = game.x + game.w;
        const int right_width = frame->w - right_x;
        const std::array<SDL_Rect, 2> rails{{{0, 0, left_width, frame->h}, {right_x, 0, right_width, frame->h}}};
        if (!std::equal(tiles.begin(), tiles.end(), previous_.begin(), previous_.end())) {
            previous_.assign(tiles.begin(), tiles.end());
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
            for (const auto& tile : tiles) {
                const auto index = static_cast<std::size_t>(tile.fighter);
                if (index >= portraits_.size() || !portraits_[index]) continue;
                auto* layer = backgrounds_[tile.left ? 0 : 1].get();
                if (!layer) continue;
                const int margin_x = std::max(2, layer->w / 25);
                const int margin_y = std::max(2, tile.height / 25);
                const int bottom = tile.left ? tile.y + tile.height :
                    std::min(tile.y + tile.height, frame->h - right_footer);
                auto* portrait = portraits_[index].get();
                const auto destination = live_art_fit(portrait->w, portrait->h,
                    {margin_x, tile.y + margin_y, layer->w - 2 * margin_x, bottom - tile.y - 2 * margin_y});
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

    static Surface load(const std::filesystem::path& file) {
        std::ifstream in(file, std::ios::binary | std::ios::ate);
        const auto bytes = in.tellg();
        constexpr auto max_file = 32 * 1024 * 1024;
        if (bytes < 24 || bytes > max_file) return {};
        in.seekg(0);
        std::vector<uint8_t> png(static_cast<std::size_t>(bytes));
        if (!in.read(reinterpret_cast<char*>(png.data()), static_cast<std::streamsize>(bytes))) return {};
        constexpr uint8_t header[] = {137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82};
        if (!std::equal(std::begin(header), std::end(header), png.begin())) return {};
        const auto dimension = [&](std::size_t at) {
            return (uint32_t(png[at]) << 24) | (uint32_t(png[at+1]) << 16) |
                   (uint32_t(png[at+2]) << 8) | png[at+3];
        };
        if (!dimension(16) || !dimension(20) || dimension(16) > 4096 || dimension(20) > 4096) return {};
        auto* io = SDL_IOFromConstMem(png.data(), png.size());
        if (!io) return {};
        Surface decoded(SDL_LoadPNG_IO(io, true));
        Surface converted(decoded ? SDL_ConvertSurface(decoded.get(), SDL_PIXELFORMAT_ARGB8888) : nullptr);
        if (converted) SDL_SetSurfaceBlendMode(converted.get(), SDL_BLENDMODE_BLEND);
        return converted;
    }

    std::array<Surface, kLiveFighterFolders.size()> portraits_{};
    std::array<Surface, 2> backgrounds_{};
    std::vector<Tile> previous_;
};

} // namespace tools
