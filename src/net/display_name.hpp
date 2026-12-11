#pragma once

#include <string_view>
#include <utf8proc.h>

namespace net {

inline constexpr std::size_t kDisplayNameBytes = 128;
inline constexpr std::size_t kDisplayNameCharacters = 24;

// Count what the player sees, rather than UTF-8 bytes or individual code points.
inline bool valid_display_name(std::string_view name) {
    if (name.size() > kDisplayNameBytes) return false;
    if (name.empty()) return true;
    std::size_t clusters = 0;
    bool visible = false;
    utf8proc_int32_t previous = 0, state = 0;
    for (std::size_t offset = 0; offset < name.size();) {
        utf8proc_int32_t point = 0;
        const auto size = utf8proc_iterate(
            reinterpret_cast<const utf8proc_uint8_t*>(name.data() + offset),
            static_cast<utf8proc_ssize_t>(name.size() - offset), &point);
        if (size <= 0) return false;
        const auto category = utf8proc_category(point);
        const bool joiner = point == 0x200C || point == 0x200D;
        if (category == UTF8PROC_CATEGORY_CC || category == UTF8PROC_CATEGORY_ZL ||
            category == UTF8PROC_CATEGORY_ZP || (category == UTF8PROC_CATEGORY_CF && !joiner)) return false;
        visible |= category != UTF8PROC_CATEGORY_ZS && category != UTF8PROC_CATEGORY_MN &&
                   category != UTF8PROC_CATEGORY_MC && category != UTF8PROC_CATEGORY_ME && !joiner;
        if ((offset == 0 || utf8proc_grapheme_break_stateful(previous, point, &state)) &&
            ++clusters > kDisplayNameCharacters) return false;
        previous = point;
        offset += static_cast<std::size_t>(size);
    }
    return visible;
}

} // namespace net
