#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <queue>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace tools::spikebot {

// ---- What the bot reads of the game (found by searching RAM across save
// states; see docs/bot.md) ----
namespace ram {
// Character objects, 0x4000 bytes each: players 1-4 from 0x1A0000, then the
// enemies from 0x1B0000.
constexpr uint32_t kPlayer = 0x1A0000, kEnemies = 0x1B0000, kSlot = 0x4000;
constexpr int kEnemySlots = 16;
// Byte +0: nonzero (1, 3, 9 seen) while the character is in play; 0 once
// knocked out, and for the slots the last area left (those who ran off).
constexpr uint32_t kLive = 0x00;
constexpr uint32_t kX = 0x10, kY = 0x14, kZ = 0x18; // position (floats; y is up)
constexpr uint32_t kHealth = 0x3F02, kMaxHealth = 0x3F04; // 16-bit
// State flags (they change all the time: no use telling fighters from
// bystanders; the game's own "break the gate" says the fight is over).
constexpr uint32_t kKind = 0x44;
// Frames since the fight in this area began (the timer shows 99 - this / 64).
constexpr uint32_t kAreaFrames = 0x11BD22;
// The red arrow ("break the gate"): from the player (+0) to where it points
// (+0xC, x y z floats), kept after the gate is broken. (0x111C84 was taken
// for "break the gate" in stage 1, but it stayed 0 at the coast road's car
// park and was 1 in the opera house's hall, a fight: not that.)
constexpr uint32_t kArrow = 0x11DF48, kArrowTarget = 0x11DF54;
// The area's phase (32-bit): 0 fighting, 1 the boss come ("HERE COMES THE
// BOSS"), 2 the gate to break, 24 the boss down (those left run off: not to be chased), 64 the
// story scene between stages (and on into stage 3's first fight);
// kAreaFrames starts again at each.
constexpr uint32_t kAreaPhase = 0x11BD24;
// 1 while a game is being played, 0 in the attract mode (after a game over:
// the shipyard's gate and the opera house's hall timed out). By diffing play
// states from three stages against three attract-mode ones.
constexpr uint32_t kPlaying = 0x110000;
// Bits, not a count: Diesel Town's boss fight is 0x401 (the boss, and 0x400:
// not known). Seen alone: 4 (an area's start, a few frames), 8 (the gate
// broken, walking on), 32 (just after a gate, before 8).
constexpr uint32_t kPhaseBoss = 1, kPhaseGate = 2;
// (the area's fight over: gate, boss down. Not 64: on through the story scene
// after a stage, but also through stage 3's first fight)
constexpr uint32_t kPhaseOver = 2 | 8 | 16 | 32;
} // namespace ram

// Inputs, active low (hardware-notes.md, Inputs).
struct Inputs {
    uint8_t bank0 = 0xFF, controls = 0xFF;
};
enum Button : int { Beat = 0, Charge, Shift, Jump, Down, Up, Right, Left };
constexpr uint8_t kCoin = 0x01, kStart = 0x10; // bank 0
inline Inputs press(std::initializer_list<Button> buttons) {
    Inputs in;
    for (Button b : buttons) in.controls = static_cast<uint8_t>(in.controls & ~(1u << b));
    return in;
}

class View {
public:
    virtual ~View() = default;
    virtual uint32_t r13() const = 0;
    virtual std::size_t player() const = 0;
    virtual uint16_t read16(uint32_t addr) const = 0;
    // Board `board`'s RAM, whichever player is controlled (linked: the red arrow is kept by
    // board 0, the master, alone: board 1's was all zero at stage 1's gate).
    virtual uint16_t read16_on(std::size_t /*board*/, uint32_t addr) const { return read16(addr); }
    float readf_on(std::size_t board, uint32_t addr) const {
        const uint32_t v = static_cast<uint32_t>(read16_on(board, addr)) << 16 | read16_on(board, addr + 2);
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    float readf(uint32_t addr) const {
        const uint32_t v = read32(addr);
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    uint32_t read32(uint32_t addr) const { return static_cast<uint32_t>(read16(addr)) << 16 | read16(addr + 2); }
};

struct Character {
    uint32_t base = 0;
    int health = 0, max_health = 0;
    float x = 0, y = 0, z = 0;
};

// The controlled player's character (player 1's on one board; linked, the one
// whose board the bot is controlling: player 2's object on board 1).
inline uint32_t me(const View& e) { return ram::kPlayer + static_cast<uint32_t>(e.player()) * ram::kSlot; }
inline Character character(const View& e, uint32_t base) {
    return {base, e.read16(base + ram::kHealth), e.read16(base + ram::kMaxHealth), e.readf(base + ram::kX),
            e.readf(base + ram::kY), e.readf(base + ram::kZ)};
}

inline uint16_t area_phase(const View& e) { return e.read16(ram::kAreaPhase + 2); }

// The enemies to fight: those with health while the area's fight is on (after
// a boss those left run off, and between stages the slots keep the last ones).
inline std::vector<Character> enemies(const View& e) {
    std::vector<Character> out;
    if (area_phase(e) & ram::kPhaseOver) return out;
    for (int i = 0; i < ram::kEnemySlots; ++i) {
        const Character ch = character(e, ram::kEnemies + static_cast<uint32_t>(i) * ram::kSlot);
        if (ch.max_health > 0 && ch.health > 0 && e.read16(ch.base + ram::kLive) >> 8 != 0) out.push_back(ch);
    }
    return out;
}

// ---- The area's floor, as the game keeps it (read from its floor query at
// 0x4FAB4, which the characters' movement calls for each of their probe
// points: x in f1, z in f3, the height to look down from in f2) ----
// A grid over the area: the pointer at r13 - 7832 points to {cells, ..., header
// at +12}; the header has the bounds (x0 +8, z0 +12, x1 +16, z1 +20) and the
// columns (+24). A cell is 1 / scale units square (scale: the float at
// 0x7F768). Each cell's entry points to its planes, 24 bytes each until a
// flags word of -1: flags, then d a b c (floats): the height at (fx, fz) within
// the cell (0..1) is d + a/(b k) fx + c/(b k) fz, k the float at 0x7F770. A
// cell lists every floor over it (a crate's top and the ground beside it,
// stairs, the floor above); the game takes the first at or below the height
// looked from. Flags bit 0x02000000: skipped by the game (not a floor);
// 0x00040000: a solid block (the warehouse's crate stacks: the character's
// probes round his body push him off it, and no jump lands on it; the way
// into the crates' pen is round by the floor below, which the bot then
// walked). As the floor query has it: 0x04000000 isn't a floor (under the
// opera house's balcony edge: the bot planned a drop onto it and couldn't
// make it); 0x02000000 is one only while a switch is on (a byte at
// *(r13 - 15084) + 19); bit 31 means nothing there (the way to Mikhail is
// 0x01000145). SPIKEBOT_SKIP=hex: flags not stood on (the solid blocks).
constexpr uint32_t kNotFloor = 0x00040000u;
struct Floor {
    struct Plane {
        uint32_t flags;
        float d, a, c; // (a and c divided by b k already)
    };
    // A wall (the hedges, fences: what the floor doesn't stop), from the wall test at
    // 0x50BBC: the grid's +8 points to a table of them, and each cell's first plane's +20
    // to its list of wall numbers (16-bit, until 0xFFFF). A wall record: flags (bit 31:
    // skipped), cos +4 and sin +8 of its direction, its ends (x y z) at +12 and +24 (y the
    // bottom), its height above each end +36, +40. In its own frame (u along it = x sin -
    // z cos, v across = z sin + x cos) it runs from u0 to u1 at v = d; it stops a body
    // coming from the side v > d, pushing it out to v = d + its radius.
    struct Wall {
        float c, s, u0, u1, d, y0, y1, h0, h1;
        uint32_t flags = 0;          // (the record's first word: byte 1 an object's index, a gate's)
        float x0 = 0, z0 = 0, x1 = 0, z1 = 0; // (its ends in the world)
    };
    float x0 = 0, z0 = 0, x1 = 0, z1 = 0, scale = 1;
    int columns = 0, rows = 0;
    bool switched = false; // (the byte at *(r13 - 15084) + 19: planes flagged 0x02000000 are floors while it's set)
    std::vector<std::vector<Plane>> cells;
    std::vector<std::vector<uint16_t>> cell_walls;
    std::vector<Wall> walls;

    // Whether walls stop a body (radius r, standing at height h) going from (ax, az) to
    // (bx, bz): the move crosses a wall's line pushed out by r, from its front, at a
    // height the wall covers.
    static constexpr float kBody = 1.6f;
    // (0.25: with 0.5 the maze's gaps a cell or two wide were shut, and the way to its
    // enemies with them; the game stops him at the walls themselves. SPIKEBOT_RADIUS=r)
    static inline const float kRadius = std::getenv("SPIKEBOT_RADIUS") ? static_cast<float>(std::atof(std::getenv("SPIKEBOT_RADIUS"))) : 0.25f;
    bool blocked(int cell_a, int cell_b, float ax, float az, float bx, float bz, float h) const {
        for (int cell : {cell_a, cell_b})
            for (uint16_t n : cell_walls[static_cast<std::size_t>(cell)]) {
                if (n >= walls.size()) continue;
                const Wall& w = walls[n];
                const float va = az * w.s + ax * w.c - w.d - kRadius, vb = bz * w.s + bx * w.c - w.d - kRadius;
                // (crossing it either way: the game pushes only from the front, but the theatre's
                // seat rows stopped the player crossing from behind, the planner's way through)
                const float vfa = va + 2 * kRadius, vfb = vb + 2 * kRadius; // (its back, pushed out too)
                static const bool one_sided = std::getenv("SPIKEBOT_ONESIDED") != nullptr;
                if (!((va >= 0 && vb < 0) || (!one_sided && vfa <= 0 && vfb > 0))) continue;
                const float t = va / (va - vb);
                const float ua = ax * w.s - az * w.c, ub = bx * w.s - bz * w.c, u = ua + (ub - ua) * t;
                const float lo = std::min(w.u0, w.u1), hi = std::max(w.u0, w.u1);
                if (u < lo - kRadius || u > hi + kRadius) continue;
                const float k = hi > lo ? std::clamp((u - w.u0) / (w.u1 - w.u0), 0.0f, 1.0f) : 0.0f;
                const float bottom = w.y0 + (w.y1 - w.y0) * k, top = bottom + w.h0 + (w.h1 - w.h0) * k;
                if (h < top && h + kBody > bottom) return true;
            }
        return false;
    }

    bool valid() const { return columns > 0; }
    // The cell of (x, z), or -1 outside.
    int cell(float x, float z) const {
        if (!(x >= x0 && z >= z0 && x < x1 && z < z1)) return -1;
        const int cx = static_cast<int>((x - x0) * scale), cz = static_cast<int>((z - z0) * scale);
        return cx < columns && cz < rows ? cz * columns + cx : -1;
    }
    // The heights of the floors over (x, z) that can be stood on, highest first as listed: a
    // cell lists the ground under a crate as well as its top, and the ground there is inside it
    // (kHeadroom: room to stand under whatever is above).
    static constexpr float kHeadroom = 1.6f;
    std::vector<float> heights(float x, float z) const {
        std::vector<float> all, floors, out; // (all: what takes room, a solid block's top too)
        const int i = cell(x, z);
        if (i < 0) return out;
        const float fx = (x - x0) * scale - std::floor((x - x0) * scale), fz = (z - z0) * scale - std::floor((z - z0) * scale);
        static const uint32_t skip = std::getenv("SPIKEBOT_SKIP") ? static_cast<uint32_t>(std::strtoul(std::getenv("SPIKEBOT_SKIP"), nullptr, 16)) : kNotFloor;
        for (const Plane& p : cells[static_cast<std::size_t>(i)]) {
            // (as the game's floor query takes them: 0x04000000 never; 0x02000000 only while the
            // switch is on; a solid block's top takes room, but isn't stood on)
            if (p.flags & 0x04000000u) continue;
            static const bool no_switch = std::getenv("SPIKEBOT_NOSWITCH") != nullptr;
            if ((p.flags & 0x02000000u) && (!switched || no_switch)) continue;
            // (planes with flags 0: not floors, ceilings it seems; taken as room-takers they hid
            // the opera house's stairs under them)
            if (p.flags == 0) continue;
            all.push_back(p.d + p.a * fx + p.c * fz);
            if (!(p.flags & skip)) floors.push_back(all.back());
        }
        for (float h : floors)
            if (std::none_of(all.begin(), all.end(), [h](float o) { return o > h + 0.01f && o < h + kHeadroom; })) out.push_back(h);
        return out;
    }
};

// A way over the floor grid (A*): from a floor to a neighbouring cell's
// floor is a walk if it rises no more than kWalkUp, a jump up to kJumpUp (a
// jump lifts the player 1.5: --moves-test), a drop down to kDropDown. Each
// point: a cell's middle on its floor, and whether it is jumped up to.
const float kWalkUp = std::getenv("SPIKEBOT_STEP") ? static_cast<float>(std::atof(std::getenv("SPIKEBOT_STEP"))) : 0.35f;
// A jump goes higher the longer the button is held (the owner): tapped 2 frames it lifts 1.5, held
// 20 it lifts 2.8 and carries on forward (over the theatre's stage wall, which no tap crossed).
constexpr int kJumpHold = 20;
// Running: the lever tapped (kRunTap frames), let go as long, then held (the guide; the owner:
// "always run to our enemy instead of walk").
const int kRunTap = std::getenv("SPIKEBOT_RUNTAP") ? std::atoi(std::getenv("SPIKEBOT_RUNTAP")) : 2;
constexpr float kJumpUp = 2.4f, kDropDown = 4.0f;
// A wall is jumped only when its top is this little above the floor (the theatre's stage wall,
// 0.85, was; the opera house's walls by its stairs, planned with 2.4, weren't: the bot shuttled
// at them instead of going round by the outdoor area).
constexpr float kWallJump = 1.0f;
constexpr float kTargetOverFloor = 2.0f; // (a target this far from its cell's nearest floor stands on it)
struct Waypoint {
    float x, y, z;
    bool jump;
};

// Cells found barred while following a way (the opera house's balcony: a railing the walls
// don't show; six turns no nearer the point headed for): left out until the area changes.
inline std::vector<Waypoint> plan_way(const Floor& f, float x, float y, float z, float tx, float ty, float tz,
                               const std::set<int>& barred, int limit = 400000) {
    std::vector<Waypoint> out;
    if (!f.valid()) return out;
    const float step = 1 / f.scale;
    auto middle = [&](int cell, float& cx, float& cz) {
        cx = f.x0 + (static_cast<float>(cell % f.columns) + 0.5f) * step;
        cz = f.z0 + (static_cast<float>(cell / f.columns) + 0.5f) * step;
    };
    // A node: a cell and one of its floors (its index in heights()).
    auto floors = [&](int cell) {
        float cx, cz;
        middle(cell, cx, cz);
        return f.heights(cx, cz);
    };
    auto nearest_floor = [&](int cell, float h) {
        const std::vector<float> hs = floors(cell);
        int best = -1;
        for (std::size_t i = 0; i < hs.size(); ++i)
            if (best < 0 || std::fabs(hs[i] - h) < std::fabs(hs[static_cast<std::size_t>(best)] - h)) best = static_cast<int>(i);
        return best;
    };
    const int c0 = f.cell(x, z), c1 = f.cell(tx, tz);
    if (c0 < 0 || c1 < 0) return out;
    const int l0 = nearest_floor(c0, y), l1 = nearest_floor(c1, ty);
    constexpr int kLevels = 16;
    if (l0 < 0 || l1 < 0 || l0 >= kLevels || l1 >= kLevels) return out;
    auto id = [](int cell, int level) { return static_cast<int64_t>(cell) * kLevels + level; };
    const int64_t goal = id(c1, l1);
    float gx, gz;
    middle(c1, gx, gz);
    // (the target's floor; or its own height when the cell lists none near it: on stage 2's
    // walkways two enemies paced a ledge whose floor the grid has in some cells and not others,
    // and where it hadn't, the ground 5.3 below was taken for theirs, the way out of reach ending
    // on a walkway near the ground instead of on the ledge; the way flipped between the two every
    // turn and the bot shuttled until the time ran out. A gate's arrow, 1.5 over its floor,
    // keeps the floor.)
    const float listed = floors(c1)[static_cast<std::size_t>(l1)];
    const float th = std::fabs(listed - ty) <= kTargetOverFloor ? listed : ty;
    std::map<int64_t, float> cost;
    std::map<int64_t, int64_t> came;
    using Item = std::pair<float, int64_t>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> open;
    cost[id(c0, l0)] = 0;
    open.push({0, id(c0, l0)});
    int expanded = 0;
    // (the target itself may be out of reach: a gate's arrow floats in the doorway, a floor
    // up; then the way goes to the cell reached nearest it)
    int64_t nearest = id(c0, l0);
    float nearest_off = 1e9f;
    while (!open.empty() && expanded < limit) {
        const auto [est, node] = open.top();
        open.pop();
        if (node == goal) break;
        ++expanded;
        const int cell = static_cast<int>(node / kLevels), level = static_cast<int>(node % kLevels);
        if (const std::vector<float> hs = floors(cell); level < static_cast<int>(hs.size())) {
            float mx, mz;
            middle(cell, mx, mz); // (its height too: not the floor under a balcony)
            const float off = std::hypot(gx - mx, gz - mz) + 2 * std::fabs(hs[static_cast<std::size_t>(level)] - th);
            if (off < nearest_off) nearest_off = off, nearest = node;
        }
        const std::vector<float> here = floors(cell);
        if (level >= static_cast<int>(here.size())) continue;
        const float h = here[static_cast<std::size_t>(level)];
        const int cx = cell % f.columns, cz = cell / f.columns;
        for (int dz = -1; dz <= 1; ++dz)
            for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dz) continue;
                const int nx = cx + dx, nz = cz + dz;
                if (nx < 0 || nz < 0 || nx >= f.columns || nz >= f.rows) continue;
                const int next = nz * f.columns + nx;
                if (barred.count(next)) continue;
                const std::vector<float> there = floors(next);
                float ax, az, bx, bz;
                middle(cell, ax, az);
                middle(next, bx, bz);
                for (std::size_t l = 0; l < there.size() && l < kLevels; ++l) {
                    const float rise = there[l] - h;
                    if (rise > kJumpUp || rise < -kDropDown) continue;
                    // A wall no higher than a jump is jumped (the theatre's stage: a step up from the
                    // aisle, "jump 1 step up to the stage", the owner).
                    bool over = false;
                    if (f.blocked(cell, next, ax, az, bx, bz, std::max(h, there[l]))) {
                        if (f.blocked(cell, next, ax, az, bx, bz, std::max(h, there[l]) + kWallJump)) continue;
                        over = true;
                    }
                    const float g = cost[node] + step * (dx && dz ? 1.414f : 1.0f) + (rise > kWalkUp || over ? 2.0f : 0.0f);
                    const int64_t n = id(next, static_cast<int>(l));
                    auto it = cost.find(n);
                    if (it != cost.end() && it->second <= g) continue;
                    cost[n] = g;
                    came[n] = node;
                    float mx, mz;
                    middle(next, mx, mz);
                    open.push({g + std::hypot(gx - mx, gz - mz), n});
                }
            }
    }
    const int64_t end = came.count(goal) ? goal : nearest;
    if (!came.count(end)) return out;
    for (int64_t n = end; came.count(n); n = came[n]) {
        const int cell = static_cast<int>(n / kLevels), level = static_cast<int>(n % kLevels);
        float mx, mz;
        middle(cell, mx, mz);
        const float h = floors(cell)[static_cast<std::size_t>(level)];
        const int pcell = static_cast<int>(came[n] / kLevels), plevel = static_cast<int>(came[n] % kLevels);
        const float ph = floors(pcell)[static_cast<std::size_t>(plevel)];
        float px, pz;
        middle(pcell, px, pz);
        out.push_back({mx, h, mz, h - ph > kWalkUp || f.blocked(pcell, cell, px, pz, mx, mz, std::max(h, ph))});
    }
    std::reverse(out.begin(), out.end());
    return out;
}

// Where to head along a way from (x, y, z): a few cells on from the point
// nearest the player (on his level), but no further than the next point
// jumped up to.
constexpr std::size_t kLookahead = 4;
inline std::optional<Waypoint> next_on_way(const std::vector<Waypoint>& way, float x, float y, float z) {
    if (way.empty()) return std::nullopt;
    std::size_t at = 0;
    float best = 1e9f;
    for (std::size_t i = 0; i < way.size(); ++i)
        if (const float d = std::hypot(way[i].x - x, way[i].z - z) + 2 * std::fabs(way[i].y - y); d < best) best = d, at = i;
    if (way[at].jump && y < way[at].y - kWalkUp) return way[at]; // (the step up not made yet)
    std::size_t to = std::min(at + kLookahead, way.size() - 1);
    for (std::size_t i = at + 1; i <= to; ++i)
        if (way[i].jump) {
            to = i;
            break;
        }
    return way[to];
}

inline float as_float(uint32_t v) {
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

inline Floor read_floor(const View& e) {
    Floor f;
    const uint32_t grid = e.read32(e.r13() - 7832);
    if (grid == 0xFFFFFFFFu || grid >= 0x800000) return f;
    const uint32_t table = e.read32(grid), header = e.read32(grid + 12);
    if (table == 0xFFFFFFFFu || table >= 0x800000 || header >= 0x800000) return f;
    f.x0 = as_float(e.read32(header + 8)), f.z0 = as_float(e.read32(header + 12));
    f.x1 = as_float(e.read32(header + 16)), f.z1 = as_float(e.read32(header + 20));
    f.columns = static_cast<int>(e.read32(header + 24));
    f.scale = as_float(e.read32(0x7F768));
    if (const uint32_t sw = e.read32(e.r13() - 15084); sw < 0x800000) f.switched = e.read16(sw + 18) & 0xFF;
    const float k = as_float(e.read32(0x7F770));
    if (f.columns <= 0 || f.columns > 4096 || !(f.scale > 0)) return Floor{};
    const float rows = std::ceil((f.z1 - f.z0) * f.scale);
    if (!(rows > 0 && rows <= 4096) || rows * static_cast<float>(f.columns) > 250000 ||
        !std::isfinite(f.x0) || !std::isfinite(f.x1)) return Floor{};
    f.rows = static_cast<int>(rows);
    f.cells.resize(static_cast<std::size_t>(f.columns) * static_cast<std::size_t>(f.rows));
    f.cell_walls.resize(f.cells.size());
    for (std::size_t i = 0; i < f.cells.size(); ++i) {
        const uint32_t first = e.read32(table + static_cast<uint32_t>(i) * 4);
        uint32_t p = first;
        for (int n = 0; p < 0x800000 && n < 64; ++n, p += 24) {
            const uint32_t flags = e.read32(p);
            if (flags == 0xFFFFFFFFu) break;
            const float b = as_float(e.read32(p + 12)) * k;
            f.cells[i].push_back({flags, as_float(e.read32(p + 4)), as_float(e.read32(p + 8)) / b, as_float(e.read32(p + 16)) / b});
        }
        if (!f.cells[i].empty())
            for (uint32_t q = e.read32(first + 20), n = 0; q < 0x800000 && n < 256; q += 2, ++n) {
                const uint16_t w = e.read16(q);
                if (w == 0xFFFF) break;
                f.cell_walls[i].push_back(w);
            }
    }
    const uint32_t walls = e.read32(grid + 8);
    uint16_t most = 0;
    for (const auto& list : f.cell_walls)
        for (uint16_t w : list) most = std::max(most, w);
    if (walls < 0x800000)
        for (uint32_t n = 0; n <= most; ++n) {
            const uint32_t r = e.read32(walls + n * 4);
            Floor::Wall w{};
            if (r < 0x800000 && !(e.read32(r) & 0x80000000u)) {
                auto at = [&](uint32_t off) { return as_float(e.read32(r + off)); };
                // (the ends in the world: x y z at +12 +16 +20 and +24 +28 +32; into the wall's frame)
                const float c = at(4), s = at(8), x0 = at(12), z0 = at(20), x1 = at(24), z1 = at(32);
                w = {c, s, x0 * s - z0 * c, x1 * s - z1 * c, z0 * s + x0 * c, at(16), at(28), at(36), at(40), e.read32(r), x0, z0, x1, z1};
            } else {
                w.d = 1e9f; // (skipped: never crossed)
            }
            f.walls.push_back(w);
        }
    return f;
}

// The area's objects that walls belong to (gates: hit, a wall's byte 1 picks an entry of the
// byte table at the object table + 24320, the object's number; 0x5103C sets that object's
// 0x08000000, and broken it has 0x04000000, which the area's script tests, condition 0x0C). The
// objects: 24 bytes each at *(r13 - 16100) + 2028, the first word their flags. A gate the script
// can tell broken has 0x01000000 (Victor's two in stage 2: 0x0B/0x0C, the arrow's, and 0x05/0x06,
// unmarked; each sends the script its own way).
struct GateObject {
    int number = 0;
    uint32_t flags = 0;
    float x = 0, y = 0, z = 0; // (the middle of its walls)
    int walls = 0;
};
inline std::vector<GateObject> gate_objects(const View& e, const Floor& f) {
    std::vector<GateObject> out;
    const uint32_t objects = e.read32(e.r13() - 16100);
    if (objects >= 0x800000) return out;
    std::map<int, GateObject> by;
    for (const Floor::Wall& w : f.walls) {
        if (w.d > 1e8f) continue; // (skipped)
        const int index = static_cast<int>(w.flags >> 8 & 0xFF);
        if (!index) continue;
        const int n = e.read16(objects + 24320 + static_cast<uint32_t>(index & ~1)) >> (index & 1 ? 0 : 8) & 0xFF;
        if (!n) continue;
        GateObject& g = by[n];
        g.number = n;
        g.x += (w.x0 + w.x1) / 2, g.y += w.y0, g.z += (w.z0 + w.z1) / 2;
        ++g.walls;
    }
    for (auto& [n, g] : by) {
        g.flags = e.read32(objects + 2028 + static_cast<uint32_t>(n) * 24);
        g.x /= static_cast<float>(g.walls), g.y /= static_cast<float>(g.walls), g.z /= static_cast<float>(g.walls);
        out.push_back(g);
    }
    return out;
}

struct Move {
    const char* name;
    std::function<Inputs(int i)> inputs;
    int length = 20; // (its own inputs this long; then beat taps to the end of a try. A move longer
                     // than a turn, a charge, is played whole.)
};

inline std::vector<Move> moves() {
    static const Button kDirs[8][2] = {{Up, Up}, {Up, Right}, {Right, Right}, {Down, Right},
                                       {Down, Down}, {Down, Left}, {Left, Left}, {Up, Left}};
    static const char* kNames[8] = {"up", "up-right", "right", "down-right", "down", "down-left", "left", "up-left"};
    std::vector<Move> m;
    // Beat taps: pressed 2 frames in every 6 (the game reads presses, not holds).
    auto tap = [](int i) { return i % 6 < 2; };
    // (ties go to the first: beat taps, which free the player from a hold;
    // waiting last)
    m.push_back({"beat", [tap](int i) { return tap(i) ? press({Beat}) : Inputs{}; }});
    m.push_back({"charge", [](int i) { return i < 16 ? press({Charge}) : Inputs{}; }});
    m.push_back({"jump", [](int i) { return i < 2 ? press({Jump}) : Inputs{}; }});
    // From a player's guide (testamentenjoyment.net/spikeout/guide-part1, see
    // docs/bot.md): beat and charge together sweep (low: hits enemies below),
    // beat and jump leap at the nearest enemy faced (the homing attack), all
    // three are the special attack (one of the special items; invincible,
    // also out of a hold), and wiggling the lever left and right escapes a hold.
    m.push_back({"sweep", [](int i) { return i < 2 ? press({Beat, Charge}) : Inputs{}; }});
    m.push_back({"homing", [](int i) { return i < 2 ? press({Beat, Jump}) : Inputs{}; }});
    m.push_back({"special", [](int i) { return i < 2 ? press({Beat, Charge, Jump}) : Inputs{}; }});
    m.push_back({"wiggle", [](int i) { return press({i % 4 < 2 ? Left : Right}); }});
    // Charge held longer (the guide: level 2 a launcher, 3 a stun, 4 a bowling strike that
    // knocks a crowd down; the gauge at the top), released and given a few frames.
    for (const int hold : {30, 45}) {
        static const char* kCharge[] = {"charge-30", "charge-45"};
        m.push_back({kCharge[(hold - 30) / 15], [hold](int i) { return i < hold ? press({Charge}) : Inputs{}; }, hold + 4});
    }
    // Beat taps walking only the 4 straight ways: with a diagonal they ended
    // like a straight one (21 moves: two rounds of the 11 workers, not three).
    for (int d = 0; d < 8; ++d) {
        const Button a = kDirs[d][0], b = kDirs[d][1];
        m.push_back({kNames[d], [a, b](int) { return press({a, b}); }});
        if (d % 2 == 0) m.push_back({nullptr, [a, b, tap](int i) { return tap(i) ? press({a, b, Beat}) : press({a, b}); }});
    }
    m.push_back({"wait", [](int) { return Inputs{}; }});
    static std::vector<std::string> names;
    if (names.empty())
        for (int d = 0; d < 8; d += 2) names.push_back(std::string(kNames[d]) + "+beat");
    for (std::size_t i = 0, d = 0; i < m.size(); ++i)
        if (!m[i].name) m[i].name = names[d++].c_str();
    return m;
}

const Button kWalk[8][2] = {{Up, Up}, {Up, Right}, {Right, Right}, {Down, Right},
                            {Down, Down}, {Down, Left}, {Left, Left}, {Up, Left}};

} // namespace tools::spikebot
