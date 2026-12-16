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

// The accepted in-game name and portrait cells. New fighter providers can use
// this layout directly; the shared dispatcher adjusts only teammate rows.
inline NativeCharacterArtLayout arcade_gameplay_character_layout() {
    NativeCharacterArtLayout layout;
    layout.name_x = 38;
    layout.name_width = 62;
    layout.lettering_x = 1;
    layout.lettering_y = 3;
    layout.lettering_width = 60;
    layout.lettering_height = 8;
    return layout;
}

// The name mask has one equal-width row of hexadecimal coverage values per
// source scanline. Portrait pixels are ARGB from any character art source.
// Spans must stay alive until make_native_character_art returns.
struct NativeCharacterArtSpec {
    std::span<const std::string_view> name_mask;
    uint32_t name_ink = 0xFFE8E8EC;
    std::span<const uint32_t> portrait;
    int portrait_source_width = 0, portrait_source_height = 0;
    int portrait_crop = 0;
    int portrait_offset_y = 0;
    uint32_t portrait_background = 0;
    NativeCharacterArtLayout layout{};
    // Simple uppercase fallback when finished arcade-size artwork is absent.
    std::string_view pixel_name;
    // Finished name artwork at native resolution, with '#' for filled pixels.
    // This takes priority over pixel_name and is used for arcade-style labels.
    std::span<const std::string_view> arcade_name_mask;
    uint32_t name_ink_end = 0;
};

// Each part can be used alone (for example, the multiplayer teammate rows).
TilegenRenderer::NativeArtPatch make_native_character_name(const NativeCharacterArtSpec& art);
TilegenRenderer::NativeArtPatch make_native_character_portrait(const NativeCharacterArtSpec& art);
// Produces both replacement cells inside the game's TileGen layer.
std::vector<TilegenRenderer::NativeArtPatch> make_native_character_art(const NativeCharacterArtSpec& art);

} // namespace m3::games
