#pragma once

namespace tools {

enum class LiveArtMode { single, slideshow, gif };

struct LiveArtOptions {
    LiveArtMode mode = LiveArtMode::single;
    int seconds = 5;
};

} // namespace tools
