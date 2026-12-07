// A cabinet out of the team, seen by the others only through what they read of it (docs/slow-players.md, step 5,
// option 3). Once a cabinet's player is gone (its game over: the team mask, the link header's +0x28, and sync_flag,
// 0x14002C, both drop it), the other cabinets' code no longer waits on it (the wait rule 0x6DBE0 and the error checks
// 0x741A8 / 0x7435C go over sync_flag's nodes only) and reads of its records only a few words: its buttons (+0x04), its
// player's first word (+0x10), the team mask it keeps (+0xD4), its join state and count (+0xD8..+0xDF) and its player
// flags (+0x100: join, new in the team, leave). Its header (the block's first 0x100 bytes) is read by the select, team
// and join screens and the join handshake. So such a cabinet's packet can be built from its header and those words
// alone (its own machine sends them), and every other byte of its records is never read while it stays out.
//
// The copies a cabinet keeps of each node: its received part (0x142000 + 0x900 i: the header, then four records of
// 0x200, by count) and the copy the link takes of it each frame (0x140400 + 0x300 i: the header's 64 words, then the
// record of count - 2 at +0x100); the node table (0x140014 + 4 (n + 1), n the node from 0) points at the copy.
#pragma once

#include "runtime/bus.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <utility>
#include <vector>

namespace tools::self_spoken {

constexpr uint32_t kSyncFlag = 0x14002C, kTeamMask = 0x140128, kNodeTable = 0x140014, kNodeCount = 0x10065A;
constexpr uint32_t kCopies = 0x140400, kCopyBytes = 0x300, kReceived = 0x142000, kPartBytes = 0x900;
constexpr uint32_t kRecordBytes = 0x200;
// The record's words the others read of a node out of the team: [from, to) within a record.
constexpr std::array<std::pair<uint32_t, uint32_t>, 4> kRead = {{{0x04, 0x08}, {0x10, 0x14}, {0xD4, 0xE0}, {0x100, 0x104}}};
// Its header's counter never read of a node out of the team either: its count (+0x1C, the wait rule's, over sync's
// nodes). Not its frames (+0x00: the link takes comm_timer each frame from the +0x00 of the copy 0x14000C points at,
// whoever's it is, 0x6F068) nor its header's number (+0x58): each zeroed, board 0 parted from the real game 5 frames
// later (2026-11-27). Both go up one a frame: a guess has them.
constexpr std::array<uint32_t, 1> kCounters = {0x1C};

inline bool read_byte(uint32_t offset) {
    for (const auto& [lo, hi] : kRead)
        if (offset >= lo && offset < hi) return true;
    return false;
}

inline uint32_t be32(std::span<const uint8_t> ram, uint32_t a) {
    return uint32_t{ram[a]} << 24 | uint32_t{ram[a + 1]} << 16 | uint32_t{ram[a + 2]} << 8 | ram[a + 3];
}

// Node `n` (from 0) as a board (its main RAM, `ram`) has it: out of its team and its sync.
inline bool out_of_team(std::span<const uint8_t> ram, uint32_t n) {
    const uint32_t bit = 0x80000000u >> n;
    return n < ram[kNodeCount] && !(be32(ram, kSyncFlag) & bit) && !(be32(ram, kTeamMask) & bit);
}
inline bool out_of_team(m3::Bus& viewer, uint32_t n) { return out_of_team(viewer.ram(), n); }

// Node `n`'s own board (`ram`): whether the other cabinets have it out of their teams. In for them only with its bit in
// its sync or its team beside another node's: a handshake both ways. Its own sync bit alone is a joining back that the
// others haven't taken (yet, or ever: a continue nobody linked, net-cases g28o 2026-12-07: sync 20000002 from 6061 to its
// game over at 8570, every other board having it out all along). out_of_team said in there: its packets went only once
// settled, the others speaking for it waited on them (each its own inputs first: ~2 s at a switch, a fault after).
inline bool out_to_others(std::span<const uint8_t> ram, uint32_t n) {
    const uint32_t count = ram[kNodeCount];
    if (n >= count) return false;
    if (count < 2) return out_of_team(ram, n); // (no other node: nobody to have it out)
    const uint32_t bit = 0x80000000u >> n;
    uint32_t others = 0;
    for (uint32_t i = 0; i < count && i < 32; ++i)
        if (i != n) others |= 0x80000000u >> i;
    const uint32_t sync = be32(ram, kSyncFlag), team = be32(ram, kTeamMask);
    return !(((sync & bit) && (sync & others)) || ((team & bit) && (team & others)));
}

// Where a board keeps node `n`'s records (its copy's record, its received part's four): the ranges never read while
// the node is out, [from, to) in RAM. None if its node table doesn't point at a copy.
inline std::vector<std::pair<uint32_t, uint32_t>> unread(std::span<const uint8_t> ram, uint32_t n) {
    std::vector<std::pair<uint32_t, uint32_t>> out;
    const uint32_t copy = be32(ram, kNodeTable + 4 * (n + 1));
    if (copy < kCopies || copy >= kCopies + 4 * kCopyBytes || (copy - kCopies) % kCopyBytes) return out;
    const uint32_t i = (copy - kCopies) / kCopyBytes;
    const auto record = [&](uint32_t at) {
        uint32_t from = 0;
        for (const auto& [lo, hi] : kRead) {
            if (lo > from) out.emplace_back(at + from, at + lo);
            from = hi;
        }
        out.emplace_back(at + from, at + kRecordBytes);
    };
    // (and its header's count, which only the wait rule reads, over sync's nodes)
    for (const uint32_t header : {copy, kReceived + kPartBytes * i})
        for (const uint32_t c : kCounters) out.emplace_back(header + c, header + c + 4);
    record(copy + 0x100);
    for (uint32_t s = 0; s < 4; ++s) record(kReceived + kPartBytes * i + 0x100 + kRecordBytes * s);
    std::sort(out.begin(), out.end());
    return out;
}
inline std::vector<std::pair<uint32_t, uint32_t>> unread(m3::Bus& viewer, uint32_t n) { return unread(viewer.ram(), n); }

// (tests: gamerun --self-spoken) Those bytes zeroed in `viewer`, as if the node had sent nothing there.
inline void reduce(m3::Bus& viewer, uint32_t n) {
    for (const auto& [lo, hi] : unread(viewer, n))
        for (uint32_t a = lo; a < hi; ++a) viewer.write8(a, 0);
}

// The machines' check that they agree (tools/net_frame.hpp's Hashes, a network game's recording): main RAM's hash
// (Recording::ram_hash's FNV-1a, a 64-bit word at a time) with the bytes the game never reads of each node out of the
// team counted as zeros. Those bytes are the one thing machines may hold differently (its own machine has its real
// records there, the others what it sent); with every node in, the same as Recording::ram_hash.
inline uint64_t net_hash(std::span<const uint8_t> ram) {
    constexpr uint32_t kFrom = kCopies, kTo = kReceived + 4 * kPartBytes; // (every copy and received part)
    std::vector<std::pair<uint32_t, uint32_t>> blank;
    if (ram.size() >= kTo)
        for (uint32_t n = 0; n < 4; ++n)
            if (out_of_team(ram, n))
                for (const auto& r : unread(ram, n)) blank.push_back(r);
    std::vector<uint8_t> window;
    if (!blank.empty()) {
        window.assign(ram.begin() + kFrom, ram.begin() + kTo);
        for (const auto& [lo, hi] : blank) std::fill(window.begin() + (lo - kFrom), window.begin() + (hi - kFrom), uint8_t{0});
    }
    uint64_t h = 0xCBF29CE484222325ull;
    for (std::size_t i = 0; i + 8 <= ram.size(); i += 8) {
        uint64_t w;
        if (!window.empty() && i >= kFrom && i < kTo) std::memcpy(&w, window.data() + (i - kFrom), 8);
        else std::memcpy(&w, ram.data() + i, 8);
        h = (h ^ w) * 0x100000001B3ull;
    }
    return h;
}

} // namespace tools::self_spoken
