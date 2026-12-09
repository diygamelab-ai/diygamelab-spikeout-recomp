// Voice control rides the existing room's peer links. Media uses its own socket.
#pragma once

#include "net/udp.hpp"

#include <array>
#include <optional>
#include <vector>

namespace net {

inline constexpr std::size_t kVoiceRoomSeats = 4;
inline constexpr std::size_t kVoiceControlBytes = 66;

struct VoiceRoomLink {
    struct Control {
        uint8_t seat;
        Address from;
        std::vector<uint8_t> data;
    };
    uint64_t id = 0;
    uint8_t local_seat = 0xFF;
    std::array<std::optional<Address>, kVoiceRoomSeats> peers;
    std::vector<Control> received;
};

} // namespace net
