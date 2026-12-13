#include "runtime/course_wall_textures.hpp"

#include <array>
#include <bit>
#include <zstd.h>

namespace m3::course_wall_textures {
namespace {
#include "course_wall_texture_data.hpp"
}

std::span<const uint16_t> texels() {
    static const auto atlas = [] {
        std::array<uint16_t, kWidth * kHeight> result{};
        const size_t bytes = result.size() * sizeof(uint16_t);
        if (ZSTD_decompress(result.data(), bytes, kWallTextureData, sizeof kWallTextureData) != bytes) {
            result.fill(0x3008);
            for (size_t row = 0; row < kHeight; ++row)
                for (size_t col = kWreath; col < kWidth; ++col) result[row * kWidth + col] = 0x8000;
        } else if constexpr (std::endian::native == std::endian::big) {
            for (uint16_t& texel : result) texel = static_cast<uint16_t>((texel >> 8) | (texel << 8));
        }
        return result;
    }();
    return atlas;
}

} // namespace m3::course_wall_textures
