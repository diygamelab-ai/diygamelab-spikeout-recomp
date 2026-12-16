#pragma once

#include <string_view>

namespace m3::games {

// Native-size gameplay lettering. H, I and K follow the arcade's character
// name pixels; M, A and L use the same two-pixel strokes and eight-row height.
// Each row is 60 pixels wide, so neither HUD position has to resample it.
inline constexpr std::string_view kMikhailArcadeName[] = {
+    "##......##.##.##......##.##......##...######...##.##........",
    "###....###.##.##....####.##......##..##....##..##.##........",
    "####..####.##.##..####...##......##.##......##.##.##........",
    "##.####.##.##.######.....##########.##########.##.##........",
    "##..##..##.##.######.....##########.##########.##.##........",
    "##......##.##.##..####...##......##.##......##.##.##........",
    "##......##.##.##....####.##......##.##......##.##.##########",
    "##......##.##.##......##.##......##.##......##.##.##########",
};

} // namespace m3::games
