#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace m3::course_night_sky {

constexpr int kWidth = 2048, kHeight = 1024;
constexpr uint32_t kFallback = 0xff1a2129;
std::span<const uint32_t> pixels();
uint32_t sample(std::span<const uint32_t> panorama, std::array<float, 3> ray);

} // namespace m3::course_night_sky
