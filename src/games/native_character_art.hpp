#pragma once

#include "runtime/tilegen.hpp"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace m3::games {

// Screen cells occupied by the arcade's local fighter name and portrait.
// A different game layout can supply different coordinates without changing
// the TileGen renderer or the character art builder.
struct NativeCharacterArtLayout {
    int name_x = 43, name_y = 8, name_width = 55, name_height = 15;
    int lettering_x = 2, lettering_y = 3, lettering_width = 47, lettering_height = 8;
    int portrait_x = 11, portrait_y = 18, portrait_width = 27, portrait_height = 37;
    int picture_y = 3, picture_height = 31;
};

// The name mask has one equal-width row of hexadecimal coverage values per
// source scanline. Portrait pixels are ARGB from any character art source.
// Spans must stay alive until make_native_character_art returns.
struct NativeCharacterArtSpec {
    std::span<const std::string_view> name_mask;
    uint32_t name_ink = 0xFFE8E8EC;
    std::span<const uint32_t> portrait;
    int portrait_source_width = 0, portrait_source_height = 0;
    int portrait_crop = 0;
    uint32_t portrait_background = 0xFF16171D;
    NativeCharacterArtLayout layout{};
};

// Produces replacement pixels inside the game's TileGen layer. This clears
// the original fighter art, and keeps the name edge transparent and smooth.
std::vector<TilegenRenderer::NativeArtPatch> make_native_character_art(const NativeCharacterArtSpec& art);

} // namespace m3::games
