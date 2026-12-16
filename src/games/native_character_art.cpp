#include "games/native_character_art.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace m3::games {

namespace {
bool draw_arcade_name(const NativeCharacterArtSpec& art, TilegenRenderer::NativeArtPatch& name) {
    const auto mask = art.arcade_name_mask;
    const auto& l = art.layout;
    if (mask.empty() || mask[0].empty() || static_cast<int>(mask.size()) > l.lettering_height ||
        static_cast<int>(mask[0].size()) > l.lettering_width) return false;
    const int width = static_cast<int>(mask[0].size());
    const int height = static_cast<int>(mask.size());
    for (const auto row : mask)
        if (static_cast<int>(row.size()) != width) return false;
    // The original arcade names finish at a common column beside the HP bar.
    const int x0 = l.lettering_x + l.lettering_width - width;
    const int y0 = l.lettering_y + (l.lettering_height - height) / 2;
    std::vector<uint8_t> filled(name.pixels.size());
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (mask[y][x] == '#')
                filled[static_cast<size_t>(y0 + y) * name.width + x0 + x] = 1;
            else if (mask[y][x] != '.') return false;

    // Black edge and lower-right shadow match the arcade's picture art.
    for (int y = 0; y < name.height; ++y)
        for (int x = 0; x < name.width; ++x) {
            const size_t at = static_cast<size_t>(y) * name.width + x;
            if (!filled[at]) continue;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int px = x + dx, py = y + dy;
                    if (px >= 0 && px < name.width && py >= 0 && py < name.height)
                        name.pixels[static_cast<size_t>(py) * name.width + px] = 0xFF000000u;
                }
            if (x + 2 < name.width && y + 2 < name.height)
                name.pixels[static_cast<size_t>(y + 2) * name.width + x + 2] = 0xFF000000u;
        }
    const uint32_t end = art.name_ink_end ? art.name_ink_end : art.name_ink;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const size_t at = static_cast<size_t>(y0 + y) * name.width + x0 + x;
            if (!filled[at]) continue;
            const int shade = x * 7 / std::max(1, width - 1);
            uint32_t colour = 0xFF000000u;
            for (int channel = 0; channel < 24; channel += 8) {
                const uint32_t left = (art.name_ink >> channel) & 255u;
                const uint32_t right = (end >> channel) & 255u;
                colour |= ((left * static_cast<uint32_t>(7 - shade) + right * static_cast<uint32_t>(shade) + 3) / 7) << channel;
            }
            name.pixels[at] = colour;
        }
    return true;
}

// Simple five-by-seven fallback glyphs for names without finished artwork.
constexpr std::array<std::array<uint8_t, 7>, 26> kPixelLetters{{
    {{14, 17, 17, 31, 17, 17, 17}}, // A
    {{30, 17, 17, 30, 17, 17, 30}}, // B
    {{14, 17, 16, 16, 16, 17, 14}}, // C
    {{30, 17, 17, 17, 17, 17, 30}}, // D
    {{31, 16, 16, 30, 16, 16, 31}}, // E
    {{31, 16, 16, 30, 16, 16, 16}}, // F
    {{14, 17, 16, 23, 17, 17, 15}}, // G
    {{17, 17, 17, 31, 17, 17, 17}}, // H
    {{31, 4, 4, 4, 4, 4, 31}},       // I
    {{7, 2, 2, 2, 18, 18, 12}},     // J
    {{17, 18, 20, 24, 20, 18, 17}}, // K
    {{16, 16, 16, 16, 16, 16, 31}}, // L
    {{17, 27, 21, 21, 17, 17, 17}}, // M
    {{17, 25, 21, 19, 17, 17, 17}}, // N
    {{14, 17, 17, 17, 17, 17, 14}}, // O
    {{30, 17, 17, 30, 16, 16, 16}}, // P
    {{14, 17, 17, 17, 21, 18, 13}}, // Q
    {{30, 17, 17, 30, 20, 18, 17}}, // R
    {{15, 16, 16, 14, 1, 1, 30}},   // S
    {{31, 4, 4, 4, 4, 4, 4}},       // T
    {{17, 17, 17, 17, 17, 17, 14}}, // U
    {{17, 17, 17, 17, 17, 10, 4}},  // V
    {{17, 17, 17, 21, 21, 21, 10}}, // W
    {{17, 17, 10, 4, 10, 17, 17}},  // X
    {{17, 17, 10, 4, 4, 4, 4}},    // Y
    {{31, 1, 2, 4, 8, 16, 31}},    // Z
}};

bool draw_pixel_name(const NativeCharacterArtSpec& art, TilegenRenderer::NativeArtPatch& name) {
    const auto& l = art.layout;
    if (art.pixel_name.empty() || l.lettering_height < 7) return false;
    const int gap = l.lettering_width >= 50 ? 2 : 1;
    const int text_width = static_cast<int>(art.pixel_name.size()) * 5 +
                           (static_cast<int>(art.pixel_name.size()) - 1) * gap;
    if (text_width > l.lettering_width) return false;
    const int x0 = l.lettering_x + (l.lettering_width - text_width) / 2;
    const int y0 = l.lettering_y + (l.lettering_height - 7) / 2;
    for (size_t letter = 0; letter < art.pixel_name.size(); ++letter) {
        const char ch = art.pixel_name[letter];
        if (ch < 'A' || ch > 'Z') return false;
        const auto& rows = kPixelLetters[static_cast<size_t>(ch - 'A')];
        const int x = x0 + static_cast<int>(letter) * (5 + gap);
        for (int y = 0; y < 7; ++y)
            for (int col = 0; col < 5; ++col)
                if (rows[y] & (16 >> col))
                    name.pixels[static_cast<size_t>(y0 + y) * name.width + x + col] = art.name_ink;
    }
    // One native pixel of shadow keeps the letters readable over the scene.
    const auto ink = name.pixels;
    for (int y = 1; y < name.height - 1; ++y)
        for (int x = 1; x < name.width - 1; ++x) {
            const size_t at = static_cast<size_t>(y) * name.width + x;
            if (ink[at]) continue;
            if (ink[at - name.width] || ink[at + name.width] || ink[at - 1] || ink[at + 1])
                name.pixels[at] = 0xFF000000u;
        }
    return true;
}
} // namespace

TilegenRenderer::NativeArtPatch make_native_character_name(const NativeCharacterArtSpec& art) {
    const auto& l = art.layout;
    if ((art.arcade_name_mask.empty() && art.pixel_name.empty() &&
         (art.name_mask.empty() || art.name_mask[0].empty())) ||
        l.name_width <= 0 || l.name_height <= 0 ||
        l.lettering_width <= 0 || l.lettering_height <= 0 || l.lettering_x < 1 || l.lettering_y < 1 ||
        l.lettering_x + l.lettering_width >= l.name_width ||
        l.lettering_y + l.lettering_height >= l.name_height)
        return {};
    TilegenRenderer::NativeArtPatch name{l.name_x, l.name_y, l.name_width, l.name_height, {}};
    name.pixels.resize(static_cast<size_t>(name.width) * name.height);
    if (!art.arcade_name_mask.empty()) {
        if (!draw_arcade_name(art, name)) return {};
        return name;
    }
    if (!art.pixel_name.empty()) {
        if (!draw_pixel_name(art, name)) return {};
        return name;
    }
    const int source_w = static_cast<int>(art.name_mask[0].size());
    const int source_h = static_cast<int>(art.name_mask.size());
    for (const auto row : art.name_mask)
        if (static_cast<int>(row.size()) != source_w) return {};

    std::vector<uint8_t> alpha(name.pixels.size());
    for (int dy = 0; dy < l.lettering_height; ++dy) {
        const int top = dy * source_h / l.lettering_height;
        const int bottom = std::max(top + 1, (dy + 1) * source_h / l.lettering_height);
        for (int dx = 0; dx < l.lettering_width; ++dx) {
            const int left = dx * source_w / l.lettering_width;
            const int right = std::max(left + 1, (dx + 1) * source_w / l.lettering_width);
            int coverage = 0;
            for (int sy = top; sy < bottom; ++sy)
                for (int sx = left; sx < right; ++sx) {
                    const char digit = art.name_mask[sy][sx];
                    coverage += digit <= '9' ? digit - '0' : digit - 'a' + 10;
                }
            const int maximum = 15 * (right - left) * (bottom - top);
            // The arcade UI is drawn at a low native resolution. A hard edge
            // keeps the sampled lettering legible when the game is enlarged.
            alpha[static_cast<size_t>(l.lettering_y + dy) * name.width + l.lettering_x + dx] =
                coverage * 2 >= maximum ? 255 : 0;
        }
    }
    for (int y = 1; y < name.height - 1; ++y)
        for (int x = 1; x < name.width - 1; ++x) {
            const size_t at = static_cast<size_t>(y) * name.width + x;
            const uint32_t a = alpha[at];
            if (a) {
                uint32_t pixel = a << 24;
                for (int channel = 0; channel < 24; channel += 8)
                    pixel |= (((art.name_ink >> channel) & 255u) * a / 255u) << channel;
                name.pixels[at] = pixel;
            } else if (alpha[at - name.width] > 70 || alpha[at + name.width] > 70 ||
                       alpha[at - 1] > 70 || alpha[at + 1] > 70) {
                name.pixels[at] = 0xFF000000u;
            }
        }

    return name;
}

TilegenRenderer::NativeArtPatch make_native_character_portrait(const NativeCharacterArtSpec& art) {
    const auto& l = art.layout;
    if (l.portrait_width <= 0 || l.portrait_height <= 0 || l.picture_y < 0 || l.picture_height <= 0 ||
        l.picture_y + l.picture_height > l.portrait_height || art.portrait_source_width <= 0 ||
        art.portrait_source_height <= 0 || art.portrait_crop < 0 ||
        2 * art.portrait_crop >= std::min(art.portrait_source_width, art.portrait_source_height) ||
        art.portrait_crop + art.portrait_offset_y < 0 ||
        art.portrait_crop - art.portrait_offset_y < 0 ||
        art.portrait.size() < static_cast<size_t>(art.portrait_source_width) * art.portrait_source_height)
        return {};
    TilegenRenderer::NativeArtPatch face{l.portrait_x, l.portrait_y, l.portrait_width, l.portrait_height, {}};
    face.pixels.assign(static_cast<size_t>(face.width) * face.height, art.portrait_background);
    const int source_area_w = art.portrait_source_width - 2 * art.portrait_crop;
    const int source_area_h = art.portrait_source_height - 2 * art.portrait_crop;
    for (int y = 0; y < l.picture_height; ++y)
        for (int x = 0; x < face.width; ++x) {
            const int sx = art.portrait_crop + x * source_area_w / face.width;
            const int sy = art.portrait_crop + art.portrait_offset_y + y * source_area_h / l.picture_height;
            const uint32_t pixel = art.portrait[static_cast<size_t>(sy) * art.portrait_source_width + sx];
            if (const uint32_t a = pixel >> 24) {
                uint32_t premultiplied = a << 24;
                for (int channel = 0; channel < 24; channel += 8)
                    premultiplied |= (((pixel >> channel) & 255u) * a / 255u) << channel;
                face.pixels[static_cast<size_t>(y + l.picture_y) * face.width + x] = premultiplied;
            }
        }
    return face;
}

std::vector<TilegenRenderer::NativeArtPatch> make_native_character_art(const NativeCharacterArtSpec& art) {
    auto name = make_native_character_name(art);
    auto portrait = make_native_character_portrait(art);
    if (name.pixels.empty() || portrait.pixels.empty()) return {};
    return {std::move(name), std::move(portrait)};
}

} // namespace m3::games
