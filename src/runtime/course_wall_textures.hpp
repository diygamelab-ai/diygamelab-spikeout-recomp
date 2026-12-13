#pragma once

#include <cstdint>
#include <span>

namespace m3::course_wall_textures {

// These rows are renderer-owned and sit after the emulated texture RAM.
constexpr uint32_t kFirstRow = 2048, kWidth = 512, kHeight = 128;
constexpr uint32_t kTile = 128, kWallpaper = 0, kWreath = 256;
std::span<const uint16_t> texels();

} // namespace m3::course_wall_textures
