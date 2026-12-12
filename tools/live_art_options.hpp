#pragma once

#include <array>
#include <string_view>

namespace tools {

enum class LiveArtMode { single, slideshow, gif };

struct LiveArtOptions {
    LiveArtMode mode = LiveArtMode::single;
    int seconds = 5;
    bool operator==(const LiveArtOptions&) const = default;
};

inline constexpr std::array kLiveFighterFolders{"spike", "white", "linda", "tenshin"};
inline constexpr std::array kLiveArtFolders{"spike", "white", "linda", "tenshin", "empty-seat", "empty-side", "solo-left", "solo-right"};
inline constexpr std::array kLiveArtLabels{"Spike", "White", "Linda", "Tenshin", "Empty seat", "Empty side", "Solo left", "Solo right"};
using LiveArtProfiles = std::array<LiveArtOptions, kLiveArtFolders.size()>;

} // namespace tools
