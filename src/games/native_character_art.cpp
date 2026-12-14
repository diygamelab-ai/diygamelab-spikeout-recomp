#include "games/native_character_art.hpp"

#include <algorithm>
#include <cstddef>

namespace m3::games {

std::vector<TilegenRenderer::NativeArtPatch> make_native_character_art(const NativeCharacterArtSpec& art) {
    const auto& l = art.layout;
    if (art.name_mask.empty() || art.name_mask[0].empty() || l.name_width <= 0 || l.name_height <= 0 ||
        l.lettering_width <= 0 || l.lettering_height <= 0 || l.lettering_x < 1 || l.lettering_y < 1 ||
        l.lettering_x + l.lettering_width >= l.name_width ||
        l.lettering_y + l.lettering_height >= l.name_height || l.portrait_width <= 0 || l.portrait_height <= 0 ||
        l.picture_y < 0 || l.picture_height <= 0 || l.picture_y + l.picture_height > l.portrait_height ||
        art.portrait_source_width <= 0 || art.portrait_source_height <= 0 || art.portrait_crop < 0 ||
        2 * art.portrait_crop >= std::min(art.portrait_source_width, art.portrait_source_height) ||
        art.portrait.size() < static_cast<size_t>(art.portrait_source_width) * art.portrait_source_height)
        return {};
    const int source_w = static_cast<int>(art.name_mask[0].size());
    const int source_h = static_cast<int>(art.name_mask.size());
    for (const auto row : art.name_mask)
        if (static_cast<int>(row.size()) != source_w) return {};

    TilegenRenderer::NativeArtPatch name{l.name_x, l.name_y, l.name_width, l.name_height, {}};
    name.pixels.resize(static_cast<size_t>(name.width) * name.height);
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
            alpha[static_cast<size_t>(l.lettering_y + dy) * name.width + l.lettering_x + dx] =
                static_cast<uint8_t>((coverage * 255 + maximum / 2) / maximum);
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
                name.pixels[at] = 0xB8000000u;
            }
        }

    TilegenRenderer::NativeArtPatch face{l.portrait_x, l.portrait_y, l.portrait_width, l.portrait_height, {}};
    face.pixels.assign(static_cast<size_t>(face.width) * face.height, art.portrait_background);
    const int source_area_w = art.portrait_source_width - 2 * art.portrait_crop;
    const int source_area_h = art.portrait_source_height - 2 * art.portrait_crop;
    for (int y = 0; y < l.picture_height; ++y)
        for (int x = 0; x < face.width; ++x) {
            const int sx = art.portrait_crop + x * source_area_w / face.width;
            const int sy = art.portrait_crop + y * source_area_h / l.picture_height;
            const uint32_t pixel = art.portrait[static_cast<size_t>(sy) * art.portrait_source_width + sx];
            if (pixel >> 24) face.pixels[static_cast<size_t>(y + l.picture_y) * face.width + x] = pixel | 0xFF000000u;
        }
    return {std::move(name), std::move(face)};
}

} // namespace m3::games
