#pragma once

#include "ui/menu.hpp"
#include "voice_playback.hpp"

#include <functional>
#include <utility>

namespace tools {
inline ui::MenuItem voice_volume_item(int& actual, std::function<bool()> available,
                                     std::function<void()> changed) {
    ui::MenuItem item{"Voice volume",
        "Voice service provided by DIY Game Lab. Received voices only. Left/Right changes 10%. 100% is the default voice level; range 0-200%. Peaks are limited.",
        [&actual] { return std::to_string(VoicePlayback::display(actual)) + "%"; },
        [&actual, available, changed](int direction) {
            if (available()) { actual = VoicePlayback::step(actual, direction); changed(); }
        }};
    item.disabled_when = [available] { return !available(); };
    // Use the existing MenuItem/RmlUi volume slider, including its 100% colour mark.
    item.help += " Mouse: click or drag the bar in 5% steps.";
    item.slider_max = 200;
    item.slider_mark = 100;
    item.level = [&actual] { return VoicePlayback::display(actual); };
    item.set = [&actual, available, changed](int level) {
        if (available()) {
            actual = VoicePlayback::actual(std::clamp((level + 2) / 5 * 5, 0, 200));
            changed();
        }
    };
    return item;
}
} // namespace tools
