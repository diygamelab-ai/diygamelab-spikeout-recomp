#include "runtime/course_night_sky.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>
#include <zstd.h>

namespace m3::course_night_sky {
namespace {
#include "course_night_sky_data.hpp"
}

std::span<const uint32_t> pixels() {
    static const auto image = [] {
        std::vector<uint32_t> destination(kWidth * kHeight);
        const size_t bytes = destination.size() * sizeof(uint32_t);
        if (ZSTD_decompress(destination.data(), bytes, kPanoramaData, sizeof kPanoramaData) != bytes)
            destination.clear();
        return destination;
    }();
    return image;
}

uint32_t sample(std::span<const uint32_t> panorama, std::array<float, 3> ray) {
    constexpr float pi = std::numbers::pi_v<float>;
    const auto [x, y, z] = ray;
    const float horizontal = std::sqrt(x * x + z * z);
    const float u = horizontal > 1e-6f ? 0.5f + std::atan2(z, x) / (2 * pi) : 0.5f;
    const float v = 0.5f - std::atan2(y, horizontal) / pi;
    const float column = u * kWidth - 0.5f;
    const float row = v * kHeight - 0.5f;
    const int col = static_cast<int>(std::floor(column));
    const int line = static_cast<int>(std::floor(row));
    const auto at = [&](int px, int py) {
        return panorama[static_cast<size_t>(std::clamp(py, 0, kHeight - 1)) * kWidth + (px & (kWidth - 1))];
    };
    const uint32_t a = at(col, line), b = at(col + 1, line), c = at(col, line + 1), d = at(col + 1, line + 1);
    const float sx = column - static_cast<float>(col), sy = row - static_cast<float>(line);
    auto channel = [&](int shift) {
        auto value = [shift](uint32_t pixel) { return static_cast<float>((pixel >> shift) & 255); };
        return static_cast<uint32_t>(std::lerp(std::lerp(value(a), value(b), sx), std::lerp(value(c), value(d), sx), sy) + 0.5f)
               << shift;
    };
    return 0xff000000u | channel(16) | channel(8) | channel(0);
}

} // namespace m3::course_night_sky
