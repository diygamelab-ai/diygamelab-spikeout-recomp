#pragma once

#include "live_art_options.hpp"
#include "ui/menu.hpp"

#include <algorithm>

namespace tools {

inline ui::MenuPage confirm_live_stream(std::function<void()> start, std::function<void()> cancel) {
    ui::MenuPage page{"Start live stream?",
        "Live stream service provided by DIY Game Lab. The broadcast includes game sound and any enabled room voice.",
        {{"Start stream", "Connect to the configured streaming service.", {}, {}, std::move(start)},
         {"Back", "Return without starting a broadcast.", {}, {}, std::move(cancel)}}};
    page.initial_selection = 1;
    return page;
}


inline ui::MenuPage live_art_settings_page(LiveArtOptions& options, std::function<void()> changed,
                                          std::function<void()> rebuild, std::function<std::string(int)> seconds_label) {
    using Mode = LiveArtMode;
    ui::MenuPage page{"Live settings", "Artwork changes take effect on the current broadcast once loaded.", {}};
    page.items.push_back({"Side artwork", "Choose how the character pictures in live-art are shown.",
        [&options]() -> ui::MenuText {
            switch (options.mode) {
            case Mode::single: return "Single image";
            case Mode::slideshow: return "Image slideshow";
            case Mode::gif: return "Looping GIF";
            }
            return {};
        },
        [&options, changed, rebuild](int step) {
            options.mode = static_cast<Mode>((static_cast<int>(options.mode) + (step < 0 ? 2 : 1)) % 3);
            changed();
            rebuild();
        }});
    if (options.mode == Mode::slideshow)
        page.items.push_back({"Change image every", "Seconds between pictures in each character's folder.",
            [&options, seconds_label] { return seconds_label(options.seconds); },
            [&options, changed](int step) {
                options.seconds = std::clamp(options.seconds + step, 1, 60);
                changed();
            }});
    return page;
}

} // namespace tools
