// Spikeout's tile layers and widescreen (m3::TileSides). The game keeps
// each tile layer in a buffer in work RAM, 64 16-bit entries a row,
// described by a block (the layer's descriptor):
//
//   +8   columns (64)        +10  rows
//   +16  the buffer          +20  the tile generator's name table it is copied to
//   +38  flags (bit 0: changed)
//
// Three routines write the buffers (found with gamerun --watch-write):
//
//   0x948c  draws a tile map from ROM (its header at 0xFFD00004 + id * 4,
//           or 0xFFC00000 + id * 4: +4 width, +6 height, the entries
//           from +8), or a part of it, with r6 = y << 16 | x in tiles
//           (either may be negative), clipping it at the layer's rows and
//           columns (blocks 0x9640-0x96a8). Each entry's top bits are given
//           through a table in work RAM (tile banks given out at run time):
//           entry = (src & 0x7f) | (table[(src >> 6) & 0xfe] & 0xff80).
//           With flag 0x8000 it fills the rectangle with the blank tile
//           (0x20) instead, through 0x7e34.
//   0x7e34  fills w x h entries from byte offset r11 (y << 7 | x << 1) with r6.
//   0x795c  clears a whole layer (r3 its descriptor) to the blank tile (or 0):
//           after the ranking's gates, say, before the attract sequence.
//   0x8200  copies a layer's changed entries to its name table (bit 15 of
//           an entry in the buffer: copied; bit 14 there becomes bit 7).
//
// The hooks: 0x9628, in the draw routine with everything worked out but
// nothing clipped yet (r25 the entries less 2 of the part of the map drawn,
// its top left corner r10/r9 in the map, r26 x r27 its size, r28 the map's
// width, r6/r5 where it goes, r19 the layer, r29 the table, r18 the flags,
// r23 the map); 0x7e34, the fill's entry; 0x8230, the copy, r16 the layer;
// 0x795c, the clear's entry (its kept columns go with the layer: they had
// stayed, the title's wall beside every screen after a game over's ranking).
// The title's doors are one map (0x53, the whole title, 62 x 48), each door
// a part of it drawn at the screen's edge, wider as it closes; the title's
// strips after the attract sequence are parts of it too. The linking
// screen's pictures (0x39-0x3c) and the ranking's (0x81) fade out at their edges: fades.
#include "games/spikeofe_hooks.hpp"

#include "games/mikhail_name_mask.hpp"
#include "games/mikhail_arcade_name.hpp"
#include "games/mikhail_selection_portrait.hpp"
#include "games/diy_mikhail_entry_art.hpp"
#include "games/games.hpp"
#include "games/native_character_art.hpp"
#include "recomp/context.hpp"
#include "recomp/frame_timing.hpp"
#include "runtime/real3d_render.hpp"
#include "runtime/soundboard.hpp"
#include "runtime/tile_sides.hpp"
#include <cmath>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <string_view>
#include <optional>
#include <cstdlib>
#include <thread>

namespace m3::games {

namespace {

constexpr uint32_t kDrawHook = 0x9628, kFillHook = 0x7E34, kCopyHook = 0x8230, kClearHook = 0x795C;
// The vblank wait's loop (0x36E04 reads the vblank count, -32712(r13), into r3; 0x36E08 reads it again into r4 until
// it differs): set_idle_skip.
constexpr uint32_t kVblankLoop = 0x36E08;
// And the main loop's waits: a word becoming non-zero (0x36EF8, -32620(r13)), the decrementer no longer negative
// (0x36F24), the vblank's other byte changing (0x36F44: -32709(r13), read into r3 at 0x36F40).
constexpr uint32_t kWordLoop = 0x36EF8, kDecLoop = 0x36F24, kIdleLoop = 0x36F44;
std::atomic<bool> idle_skip{std::getenv("SPIKEOUT_NO_IDLE_SKIP") == nullptr}; // (tests: SPIKEOUT_NO_IDLE_SKIP=1 off)
// The main loop's top (0x118AC, 8 cycles: lwz, addi, stw ... as the lifter counts its block), where link_frame
// (0x6D758) branches back when it holds a frame back (b 0x118AC after main_after_link, 0x36E94): the branch nests the
// loop in a C++ call that never returns (recomp::Context::restart_at). Off with SPIKEOUT_NO_LOOP_RESTART=1 (tests).
constexpr uint32_t kLoopTop = 0x118AC, kLoopTopCycles = 8;
const bool loop_restart = std::getenv("SPIKEOUT_NO_LOOP_RESTART") == nullptr;
constexpr uint32_t kNameTables = 0xF10F8000, kNameTableSize = 0x2000;
constexpr uint16_t kBlank = 0x20; // the tile the clear flag fills with
// The staff credits' set-up fills their names' column (layer 0, 28 x 64
// from column 36) from 0xa164, before the sunset fades in, some 160 frames
// before their first map (the heading, 0xea).
constexpr uint32_t kCreditsSetUp = 0xA168;
// The title (map 0x53) and its wall's repeat past the map's edge: the
// rivets are about 50 pixels apart, and 31 columns on (a door's width, half
// the title) keeps that spacing across the join (49 and 48 pixels) and
// joins its photo best of the spacings that do (measured on the still
// title's layer: an average step of 19.7 and 19.1 across the joins, 14
// between neighbouring columns within the photo).
constexpr uint16_t kTitleMap = 0x53;
constexpr int32_t kTitleWallRepeat = 31;

// Pictures that fade out at an edge, past which the fading goes on
// (m3::TileSides::kFade): bit 0 the left edge, bit 1 the right.
// - The linking screen (a player joining a game in progress: "THE NEW
//   TEAM", the joining fighter, one map each, 0x39-0x3c, 62 x 48): a
//   spotlight on white, near black at the left edge. Its right edge is plain
//   white, carried as usual.
// - The ranking after a game over (TOP SPIKERS, 0x81, 62 x 48): a red
//   spotlight, near black at both edges (its rows' edge tiles carried on had
//   made the sides bright red).
int fades(uint16_t map) {
    if (map >= 0x39 && map <= 0x3C) return 1;
    if (map == 0x81) return 3;
    return 0;
}

// The game's HUD (the window's "Widescreen HUD", m3::TileSides::hud_mark): the cells drawn while one of its
// HUD routines runs, told by the return addresses its calls wait for (recomp::Context::return_address). The game
// screen's every-frame HUD routine (0x13654) calls each part in turn (seen drawing, gamerun with
// SPIKEOUT_HUD_DEBUG=1): the face (0x1A804, returning to 0x137D8), the enemy's panel (0x1ADE8, 0x137DC: its
// face, name and bar), SUPER ATTACK and its lightning (0x1B67C, 0x13804), the K.O. count (0x1BCE8, 0x1381C), the
// name and score (0x2A4AC, 0x13828) and the radar's panel (0x6252C, 0x13834); the credits (0x1DC48, from the coin
// and start routine, 0x11D8C), and a hit's points under the enemy's panel ("40 PTS": drawn from the hit's scoring,
// 0x29C28-0x2A12C). Not the time's digits (0x1BAB0, 0x13810) nor the time panel (0x1DA60, 0x13844: TIME and its
// banners, FIGHT!!, BREAK THE GATE!!), nor the tile scripts (0x13868, 0x13848: START!!, the bonus tally): the
// middle, which stays. Every write routine those use is watched: the tile map draw (0x9628), the fill (0x7E34)
// and one character (0x7A68: r3 the layer, r11 the byte offset); and as the energy bars are written straight into
// the buffer (0x9800's cell writers), the HUD layer's buffer is looked at as each part starts (kHudParts) and again
// where it returns: what it wrote is marked (each entry written loses the buffer's copied bit, set by the copy).
// (0x137D8 isn't a block of its own, the boss's bar called straight after: the face's watch ends as that starts.)
// The credits' routine also writes the screens' own lines at the bottom (CREDIT(S), PRESS START BUTTON under the
// continue count and the title): marked too, the middle's staying there (TileSides::hud). And a HUD cell
// that something else writes over (the game's own screens after play) is the HUD's no longer: at each copy of the
// layer, the cells changed since the last that no HUD part wrote this time.
constexpr uint32_t kPutCharHook = 0x7A68;
constexpr int kHudLayer = 0;
constexpr std::array<uint32_t, 7> kHudReturns = {0x137D8, 0x137DC, 0x13804, 0x1381C, 0x13828, 0x13834, 0x11D8C};
constexpr std::array<uint32_t, 7> kHudParts = {0x1A804, 0x1ADE8, 0x1B67C, 0x1BCE8, 0x2A4AC, 0x6252C, 0x1DC48};
// The HUD layer's buffer in work RAM (empty: not known yet, or not there).
std::span<const uint8_t> hud_buffer(recomp::Context& c) {
    const uint32_t at = c.bus.tile_sides().buffers[kHudLayer];
    constexpr std::size_t size = TileSides::kRows * TileSides::kColumns * 2;
    const auto ram = static_cast<const Bus&>(c.bus).ram();
    if (at == 0 || at >= ram.size() || ram.size() - at < size) return {};
    return ram.subspan(at, size);
}
// A cell drawn by `by` (the HUD part's return address, 0: not the HUD's; kHitPoints: a hit's points).
constexpr uint32_t kHitPoints = 1;
// The copyright line under the title and PRESS START BUTTON: the SEGA logo (its map's draw returning to 0x1A780),
// (C)SEGA (0x1A7A8) and the years (0x1A7D0's characters); the logo to the right corner, the line with it.
constexpr std::array<uint32_t, 3> kCopyrightReturns = {0x1A780, 0x1A7A8, 0x1A7D0};
// The HUD part's number in the marks (TileSides::hud_mark: one part's cells form the pieces moved; the copyright
// line's three one part, moved together): 0 none, 1 a hit's points, 2 the copyright line, 3 on kHudReturns'.
uint8_t hud_part(uint32_t by) {
    if (by == 0) return 0;
    if (by == kHitPoints) return 1;
    if (std::find(kCopyrightReturns.begin(), kCopyrightReturns.end(), by) != kCopyrightReturns.end()) return 2;
    const auto at = std::find(kHudReturns.begin(), kHudReturns.end(), by);
    return static_cast<uint8_t>(3 + (at - kHudReturns.begin())); // (one past them: a part not listed, never seen)
}
void set_hud(TileSides& sides, int layer, int row, int column, uint32_t by) {
    const bool hud = by != 0;
    // The face routine also draws the other players' names and energy bars.
    // Its teammate rows start at 43-45, with a two-tile stride and a variant
    // 18 columns to the left. The own portrait/bar is in the upper rows.
    const bool teammate = by == 0x137D8 && layer == kHudLayer &&
                          row >= 41 && row <= 48 && column >= 24 && column < 62;
    sides.hud_mark(layer, row, column, hud_part(by), teammate);
    if (hud && layer == kHudLayer && row >= 0 && row < TileSides::kRows && column >= 0 && column < TileSides::kColumns)
        sides.hud_watch.touched[static_cast<std::size_t>(row * TileSides::kColumns + column)] = 1;
}
// A HUD part returning to `pc`, or starting (the address it returns to in LR).
void hud_part_end(recomp::Context& c, uint32_t pc) {
    TileSides& sides = c.bus.tile_sides();
    if (sides.hud_watch.until != pc || pc == 0) return;
    sides.hud_watch.until = 0;
    const auto buffer = hud_buffer(c);
    if (buffer.empty()) return;
    for (std::size_t i = 0; i < buffer.size(); i += 2)
        if (buffer[i] != sides.hud_watch.before[i] || buffer[i + 1] != sides.hud_watch.before[i + 1])
            set_hud(sides, kHudLayer, static_cast<int>(i / 2 / TileSides::kColumns), static_cast<int>(i / 2 % TileSides::kColumns), pc);
}
// The HUD layer about to be copied: its cells changed since the last copy that no HUD part wrote aren't the HUD's.
void hud_copied(recomp::Context& c) {
    TileSides& sides = c.bus.tile_sides();
    const auto buffer = hud_buffer(c);
    if (buffer.empty()) return;
    auto& w = sides.hud_watch;
    for (std::size_t i = 0; i < buffer.size(); i += 2) {
        const std::size_t cell = i / 2;
        // (the entry less its copied bit, bit 15: the buffer's big-endian halfword's first byte's top bit)
        const bool changed = (buffer[i] & 0x7F) != (w.seen[i] & 0x7F) || buffer[i + 1] != w.seen[i + 1];
        if (changed && !w.touched[cell])
            sides.hud_mark(kHudLayer, static_cast<int>(cell / TileSides::kColumns), static_cast<int>(cell % TileSides::kColumns), 0);
    }
    std::copy(buffer.begin(), buffer.end(), w.seen.begin());
    w.touched.fill(0);
}
void hud_part_start(recomp::Context& c) {
    TileSides& sides = c.bus.tile_sides();
    if (sides.hud_watch.until == 0x137D8) hud_part_end(c, 0x137D8); // (the face's: see above)
    sides.hud_watch.until = 0;
    const auto buffer = hud_buffer(c);
    if (buffer.empty() || std::find(kHudReturns.begin(), kHudReturns.end(), c.cpu.lr) == kHudReturns.end()) return;
    std::copy(buffer.begin(), buffer.end(), sides.hud_watch.before.begin());
    sides.hud_watch.until = c.cpu.lr;
}
constexpr uint32_t kHitPointsStart = 0x29C28, kHitPointsEnd = 0x2A12C;
uint32_t in_hud(const recomp::Context& c) { // (the HUD part drawing: set_hud's `by`)
    const std::size_t depth = std::min<std::size_t>(c.return_depth(), 4096);
    for (std::size_t i = depth; i-- > 0;) {
        const uint32_t to = c.return_address(i);
        if (std::find(kHudReturns.begin(), kHudReturns.end(), to) != kHudReturns.end()) return to;
        if (to >= kHitPointsStart && to < kHitPointsEnd) return kHitPoints;
        if (std::find(kCopyrightReturns.begin(), kCopyrightReturns.end(), to) != kCopyrightReturns.end()) return to;
    }
    return 0;
}
void mark_hud(recomp::Context& c, int layer, int32_t x, int32_t y, int32_t w, int32_t h) {
    const uint32_t hud = in_hud(c);
    static const bool debug = std::getenv("SPIKEOUT_HUD_DEBUG") != nullptr;
    if (debug) {
        std::fprintf(stderr, "hud %x layer %d x %d y %d w %d h %d pc %x calls", hud, layer, x, y, w, h, c.cpu.pc);
        for (std::size_t i = 0; i < std::min<std::size_t>(c.return_depth(), 4096); ++i)
            std::fprintf(stderr, " %x", c.return_address(i));
        std::fprintf(stderr, "\n");
    }
    TileSides& sides = c.bus.tile_sides();
    for (int32_t row = std::max(y, 0); row < std::min(y + h, int32_t{TileSides::kRows}); ++row)
        for (int32_t column = std::max(x, 0); column < std::min(x + w, int32_t{TileSides::kColumns}); ++column)
            set_hud(sides, layer, row, column, hud);
}

// The tile layer a descriptor is copied to (-1: none known); its columns and rows.
int layer_of(recomp::Context& c, uint32_t desc, int& columns, int& rows) {
    const uint32_t table = c.bus.read32(desc + 20);
    columns = static_cast<int16_t>(c.bus.read16(desc + 8));
    rows = static_cast<int16_t>(c.bus.read16(desc + 10));
    if (table < kNameTables || (table - kNameTables) % kNameTableSize || (table - kNameTables) / kNameTableSize >= 4) return -1;
    if (columns != TileSides::kColumns || rows <= 0 || rows > TileSides::kRows) return -1;
    return static_cast<int>((table - kNameTables) / kNameTableSize);
}

// The draw routine at 0x9628: a part of a map (x0, y0 from its top left
// corner, w x h; all of it without a part given) about to go at column x,
// row y. Past the screen's edges go the part's columns there, and where the
// part reaches an edge, the map's columns beyond it, as far as the map goes
// (the doors: the half of the title not yet on the screen, or gone from
// it); never the map's columns between the part's inner end and an edge.
void draw(recomp::Context& c) {
    const auto& r = c.cpu.gpr;
    int columns = 0, rows = 0;
    const int layer = layer_of(c, r[19], columns, rows);
    if (layer < 0) return;
    TileSides& sides = c.bus.tile_sides();
    const auto map = static_cast<uint16_t>(r[23]);
    const auto x = static_cast<int32_t>(r[6]), y = static_cast<int32_t>(r[5]);
    const auto w = static_cast<int32_t>(r[26]), h = static_cast<int32_t>(r[27]);
    sides.begin_map(layer, map, y, y + std::max(h, 0));
    mark_hud(c, layer, x, y, w, h);
    const auto stride = static_cast<int32_t>(r[28]), x0 = static_cast<int32_t>(r[10]), y0 = static_cast<int32_t>(r[9]);
    if (w <= 0 || h <= 0 || stride <= 0 || stride > 1024) return;
    // The map's entries less 2 (its header's height just before them).
    const uint32_t base = r[25] - static_cast<uint32_t>(y0 * stride + x0) * 2;
    const auto height = static_cast<int32_t>(c.bus.read16(base));
    const bool clear = (r[18] & 0x8000) != 0;
    const bool reaches_left = x <= 0, reaches_right = x + w >= TileSides::kScreen;
    auto source = [&](int32_t mr, int32_t mc) { return c.bus.read16(base + 2 + static_cast<uint32_t>(mr * stride + mc) * 2); };
    // Past the map's own edge: in rows whose edge on that side is the row's
    // background (at least 4 of its tiles: the title's band, its logo and the
    // black bar), that tile carried on, as the tile generator carries a still
    // picture's (TilegenRenderer::set_extend). In the title's other rows (its
    // riveted wall, a photo of 62 different tiles a row: none repeats), the
    // title itself again kTitleWallRepeat columns along. Other maps' other
    // rows are left to widescreen's usual sides.
    auto background = [&](int32_t mr, int32_t edge) {
        const uint16_t tile = source(mr, edge);
        int count = 0;
        for (int32_t mc = 0; mc < stride && count < 4; ++mc) count += source(mr, mc) == tile;
        return count >= 4;
    };
    const bool title = map == kTitleMap && stride > kTitleWallRepeat;
    auto put = [&](int32_t row, int32_t column, bool carry) {
        const bool part = column >= x && column < x + w;
        if (!part && !(column < x ? reaches_left : reaches_right)) return;
        const int32_t mr = y0 + (row - y);
        int32_t mc = x0 + (column - x);
        if (carry) {
            mc = std::clamp(mc, 0, stride - 1);
        } else {
            while (mc < 0) mc += kTitleWallRepeat;
            while (mc >= stride) mc -= kTitleWallRepeat;
        }
        uint16_t entry = kBlank;
        if (!clear) {
            const uint16_t src = source(mr, mc);
            const auto bank = static_cast<uint16_t>(c.bus.read16(r[29] + ((src >> 6) & 0xFEu)));
            entry = static_cast<uint16_t>((src & 0x7F) | (bank & 0xFF80));
        }
        sides.draw(layer, row, column, entry, map);
    };
    for (int32_t row = std::max(y, 0); row < std::min(y + h, rows); ++row) { // (clipped as the game does)
        const int32_t mr = y0 + (row - y);
        if (mr < 0 || mr >= height) continue;
        if (reaches_left && !clear && (fades(map) & 1)) {
            for (int32_t column = -TileSides::kSide; column < 0; ++column) sides.fade(layer, row, column, map);
        } else if (reaches_left) {
            const bool carry = background(mr, 0);
            if (carry || title)
                for (int32_t column = -TileSides::kSide; column < 0; ++column) put(row, column, carry);
        }
        if (reaches_right && !clear && (fades(map) & 2)) {
            for (int32_t column = TileSides::kScreen; column < TileSides::kScreen + TileSides::kSide; ++column)
                sides.fade(layer, row, column, map);
        } else if (reaches_right) {
            const bool carry = background(mr, stride - 1);
            if (carry || title)
                for (int32_t column = TileSides::kScreen; column < TileSides::kScreen + TileSides::kSide; ++column)
                    put(row, column, carry);
        }
    }
}

// The fill routine: one reaching the screen's edge empties what was kept past it on its rows.
void fill(recomp::Context& c) {
    const auto& r = c.cpu.gpr;
    int columns = 0, rows = 0;
    const int layer = layer_of(c, r[3], columns, rows);
    if (layer < 0) return;
    const auto w = static_cast<int32_t>(r[4]), h = static_cast<int32_t>(r[5]);
    // (the offset may be negative: the title's last band clear starts a row above the layer)
    const int32_t row_bytes = columns * 2, offset = static_cast<int32_t>(r[11]);
    const int32_t y = offset >= 0 ? offset / row_bytes : -((-offset + row_bytes - 1) / row_bytes);
    const int32_t x = (offset - y * row_bytes) / 2;
    mark_hud(c, layer, x, y, w, h);
    const bool left = x == 0, right = x + w >= TileSides::kScreen;
    if (c.cpu.lr == kCreditsSetUp) c.bus.tile_sides().begin_credits();
    if (!left && !right) return;
    for (int32_t row = y; row < y + h && row < rows; ++row) {
        if (left) c.bus.tile_sides().fill_edge(layer, row, false);
        if (right) c.bus.tile_sides().fill_edge(layer, row, true);
    }
}

// One character (layer_put_char's entry): r3 the layer, r11 the byte offset of its entry.
void put_char(recomp::Context& c) {
    int columns = 0, rows = 0;
    const int layer = layer_of(c, c.cpu.gpr[3], columns, rows);
    if (layer < 0) return;
    const auto offset = static_cast<int32_t>(c.cpu.gpr[11]);
    if (offset < 0) return;
    // Its cells by the font (r5): 5 a column of two (the attract's CREDIT(S)), 6 and 7 two columns of three (PRESS
    // START BUTTON), the others one.
    const uint32_t font = c.cpu.gpr[5];
    const int w = font == 6 || font == 7 ? 2 : 1, h = font == 5 ? 2 : font == 6 || font == 7 ? 3 : 1;
    mark_hud(c, layer, (offset % (columns * 2)) / 2, offset / (columns * 2), w, h);
}

void copy(recomp::Context& c) {
    int columns = 0, rows = 0;
    const int layer = layer_of(c, c.cpu.gpr[16], columns, rows);
    if (layer < 0) return;
    c.bus.tile_sides().buffers[static_cast<std::size_t>(layer)] = c.bus.read32(c.cpu.gpr[16] + 16);
    if (layer == kHudLayer) hud_copied(c);
    c.bus.tile_sides().copy(layer);
}

// The clear routine: the whole layer blank, what was kept past its edges too.
void clear(recomp::Context& c) {
    int columns = 0, rows = 0;
    const int layer = layer_of(c, c.cpu.gpr[3], columns, rows);
    if (layer >= 0) c.bus.tile_sides().clear_layer(layer);
}

} // namespace

namespace {
constexpr uint32_t kPlayerBase = 0x1A0000, kPlayerStride = 0x4000;
bool is_player(uint32_t actor) {
    const uint32_t offset = actor - kPlayerBase;
    return offset < 4 * kPlayerStride && offset % kPlayerStride == 0;
}
constexpr uint32_t kActorId = 0x3F00, kActorProfile = 0x50, kAction = 0x3C;
constexpr uint32_t kMikhailProfile = 0xFFF2C29C, kLocalPlayer = 0x104024;
constexpr uint8_t kWhite = 1, kFinalMikhail = 0x4F;
constexpr uint8_t kMikhailChoice = 4;
constexpr uint32_t kOpenFighterSelect = 0x75CA0, kMoveFighterCursor = 0x75F58;
constexpr uint32_t kCommitFighter = 0x4AC48, kFighterSelectObject = 0x104134;
constexpr uint32_t kQueueSelectionName = 0x76044;
constexpr uint32_t kSpawnFighterChoice = 0x73360, kRestoreFighterChoice = 0x5A2E4;
constexpr uint32_t kSaveCheckpointFighter = 0x72CCC;
constexpr uint32_t kFighterRecords = 0x140014;
constexpr uint32_t kOpenContinueSelect = 0x4B7CC, kMoveContinueCursor = 0x4B89C;
constexpr uint32_t kCommitContinue = 0x4B8E8, kApplyContinueChoice = 0x5B374;
constexpr uint32_t kQueueContinueName = 0x4B904;
constexpr uint32_t kContinueCursor = 0x106242, kLocalFighterChoice = 0x140125;
constexpr uint32_t kContinueFlags = 0x106004;
constexpr uint32_t kContinuePicking = 0x200, kContinueConfirmed = 0x100;
constexpr uint32_t kLoadProfile = 0x1E5F8, kProfileLoaded = 0x1E634, kRunAction = 0x1EDE4;
constexpr uint32_t kAllocateWeapon = 0x39CDC, kAllocatePrimaryReturn = 0x1E550, kEquipWeapons = 0x3D790;
constexpr uint32_t kInputScriptSelected = 0x239D8;
constexpr uint32_t kSelectExpression = 0x35F58, kSelectDefaultFace = 0x35F68;
constexpr uint32_t kMikhailInputScript = 0xFFF204E0, kWhiteInputScript = 0xFFF290CC;
constexpr uint32_t kHeldItems = 0x3498; // Two 16-bit object IDs, zero for an empty hand.
constexpr uint32_t kHeldHandFlags = 0x349D, kHeldAttackData = 0x34B4;
constexpr uint32_t kItemObjects = 0x1F3F44, kItemObjectSize = 0xBC, kMaxItemObject = 0x105;
constexpr uint32_t kBossSwordType = 0x2A, kBossSwordDescriptor = 0xFFF6FD34;
constexpr uint16_t kIdle = 0x15E;
constexpr uint8_t kBeatButton = 0x01, kChargeButton = 0x02, kShiftButton = 0x04;
constexpr uint8_t kAttackButtons = 0x0F, kDirections = 0xF0;
constexpr uint32_t kQueuedAction = 0x38, kActionFlags = 0x44;
constexpr uint32_t kIdleFlag = 0x00400000, kWalkFlag = 0x00200000, kRunFlag = 0x00000004;
// The guest's action dispatcher starts a dash with command class 0x0C.
constexpr uint32_t kDashCommand = 0x0C000000;
constexpr uint16_t kBeatChain[] = {0xAEA, 0xAE8, 0xAE9};
constexpr uint16_t kChargeQuick = 0xA06, kChargeShort = 0xA07, kChargeMiddle = 0xA08;
constexpr uint8_t kShortChargeTicks = 10, kMiddleChargeTicks = 24, kFullChargeTicks = 50;
constexpr uint16_t kNativeChargeTurn = 0x14E, kNativeShiftBeatTurn = 0x56F;
constexpr uint16_t kShiftStance = 0x74D, kForwardShiftBeat = 0xAE7;
// Observed on the original Area 53 boss: flash, sword strike 8 ticks later,
// and the fire follow-up 40 ticks after the sword strike when it connects.
constexpr uint16_t kWindup = 0x8E6, kSword = 0xD1A, kFire = 0xD1B;

// The original arena uploads Mikhail's eight tiles (with mipmaps) from CROM
// bank 7 into the enemy atlas at y=1536. P1's model uses y=1024 instead.
// Reuse White's texture destinations, including the other linked players' atlases.
constexpr uint32_t kCopyCharacterTexture = 0x58934, kCopyQueuedTextureReturn = 0x5882C;
constexpr uint32_t kUploadCharacterTexture = 0x588A8, kUploadQueuedTextureReturn = 0x58840;
constexpr uint32_t kTextureStaging = 0x694008;
constexpr uint32_t kCostumeCompareWaiting = 0x7352C, kCostumeCompareAssigned = 0x735C4;
constexpr uint32_t kCostumeTask = 0x104114, kFirstCostume = 96;
constexpr uint32_t kWhiteCostumeTextures = 0xFFF6C8A0, kMikhailTextures = 0xFF7AA304;
constexpr uint32_t kTextureTileStride = 0xAAA0, kCostumeBank = 7;
// The upload includes the final 2x2 mip just beyond the stride.
constexpr size_t kTextureUploadTexels = kTextureTileStride / 2 + 4;
constexpr uint32_t kTextureTileCount = 8, kWhiteCostumeCount = 4;
constexpr uint32_t kFirstFighterAtlas = 0xA1924, kFighterAtlasStride = 0x28;

bool mikhail_seat(const recomp::Context& c, uint32_t seat) {
    return seat < 4 && (c.mikhail_fighters & (1u << seat));
}

uint8_t mikhail_costume(recomp::Context& c, uint32_t seat) {
    const uint32_t task = c.read32(kCostumeTask);
    if (seat >= 4 || task < 0x110000 || task >= 0x120000) return 0;
    const uint8_t costume = c.read8(task + kFirstCostume + seat);
    return costume < kWhiteCostumeCount ? costume : 0;
}

bool has_mikhail_clothing(uint32_t tile) {
    // Tile 0 is hair and tile 2 holds the face. The lower half of tile 4
    // contains the gloves and hand details; the upper half has boots and collar.
    return tile != 0 && tile != 2;
}

uint16_t recolour_mikhail_clothing(uint16_t texel, uint8_t costume) {
    const int red = (texel >> 10) & 31, green = (texel >> 5) & 31, blue = texel & 31;
    // Retain transparency and the warm metal trim in each costume.
    if (red > blue + 4 && green > blue + 3) return texel;

    struct Pair {
        std::array<int, 3> cloth, accents;
    };
    constexpr std::array colours{
        Pair{{31, 8, 10}, {15, 16, 18}}, // wine red, charcoal
        Pair{{8, 16, 31}, {18, 27, 31}}, // navy, ice blue
        Pair{{8, 25, 12}, {31, 23, 6}},  // forest green, gold
    };
    const bool purple = blue >= green + 4 && red >= green + 2;
    const auto& palette = colours[costume - 1];
    const auto& tint = purple ? palette.accents : palette.cloth;
    const int shade = purple ? std::min(31, (2 * red + green + blue) / 2 + 4)
                             : std::min(31, (red + 2 * green + blue) * 5 / 16);
    // Carry the underlying folds and highlights through the tint.
    auto channel = [&](size_t c) { return ((tint[c] * shade + 15) / 31); };
    return static_cast<uint16_t>((texel & 0x8000) | (channel(0) << 10) | (channel(1) << 5) | channel(2));
}

void read_mikhail_tile(const RomSet& rom, uint32_t tile, uint8_t costume, std::span<uint16_t> texels) {
    const uint32_t source = kMikhailTextures + tile * kTextureTileStride;
    for (size_t i = 0; i < texels.size(); i += 2) {
        const auto word = rom.read_program32(source + static_cast<uint32_t>(i * 2), kCostumeBank);
        texels[i] = static_cast<uint16_t>(word);
        texels[i + 1] = static_cast<uint16_t>(word >> 16);
    }
    if (!costume || !has_mikhail_clothing(tile)) return;

    size_t offset = 0;
    for (int side = 128; side >= 2; side /= 2) {
        const int block = std::min(side, 8);
        const int blocks_wide = side / block;
        const int limit = tile == 4 ? side / 2 : side;
        for (int y = 0; y < limit; ++y) {
            const size_t row = offset + static_cast<size_t>((y / block) * blocks_wide * block * block);
            const int in_block = y % block;
            for (int x = 0; x < side; x += 2) {
                // Swizzled pairs of adjacent texels, as in Real3d::store.
                const size_t pair = row + static_cast<size_t>((x / block) * block * block +
                    (in_block / 2) * 2 * block + (in_block % 2) * 2 + (x % block / 2) * 4);
                texels[pair] = recolour_mikhail_clothing(texels[pair], costume);
                texels[pair + 1] = recolour_mikhail_clothing(texels[pair + 1], costume);
            }
        }
        offset += static_cast<size_t>(side * side);
    }
}

void recolour_queued_mikhail_texture(recomp::Context& c) {
    if (c.cpu.lr != kUploadQueuedTextureReturn || c.bus.crom_bank() != kCostumeBank) return;
    const uint32_t source_offset = c.cpu.gpr[3] - kMikhailTextures;
    const uint32_t tile = source_offset / kTextureTileStride;
    if (tile >= kTextureTileCount || source_offset % kTextureTileStride || !has_mikhail_clothing(tile)) return;
    for (uint32_t seat = 0; seat < 4; ++seat) {
        const uint32_t header = c.read32(kFirstFighterAtlas + seat * kFighterAtlasStride + tile * 4);
        if (header != c.cpu.gpr[4] || !mikhail_seat(c, seat)) continue;
        const uint8_t costume = mikhail_costume(c, seat);
        if (!costume) return;

        std::vector<uint16_t> texels(kTextureUploadTexels);
        read_mikhail_tile(c.bus.roms(), tile, costume, texels);
        for (size_t i = 0; i < texels.size(); i += 2) {
            const uint32_t word = (static_cast<uint32_t>(texels[i + 1]) << 16) | texels[i];
            // The guest's texture copier stores little-endian words for DMA.
            c.write32(kTextureStaging + static_cast<uint32_t>(i * 2), bswap32(word));
        }
        return;
    }
}

void redirect_white_texture(recomp::Context& c) {
    if (c.cpu.lr != kCopyQueuedTextureReturn || c.bus.crom_bank() != kCostumeBank) return;
    const uint32_t atlas = c.cpu.gpr[5] - kFirstFighterAtlas;
    if (atlas >= 4 * kFighterAtlasStride || atlas % kFighterAtlasStride ||
        !(c.mikhail_fighters & (1u << (atlas / kFighterAtlasStride)))) return;
    const uint32_t tile = c.cpu.gpr[3] / 4;
    if (tile >= kTextureTileCount || c.cpu.gpr[3] % 4) return;
    const uint32_t offset = tile * kTextureTileStride;
    if (c.cpu.gpr[4] != offset) return;
    for (uint32_t costume = 0; costume < kWhiteCostumeCount; ++costume) {
        const uint32_t rom_address = 0xFF000000 | (c.read32(kWhiteCostumeTextures + costume * 4) & 0x00FFFFFF);
        if (c.cpu.gpr[20] == rom_address + offset) {
            c.cpu.gpr[20] = kMikhailTextures + offset;
            return;
        }
    }
}

uint32_t sword_object(recomp::Context& c, uint16_t id) {
    if (!id || id > kMaxItemObject) return 0;
    const uint32_t object = kItemObjects + id * kItemObjectSize;
    return c.read32(object + 4) == kBossSwordDescriptor ? object : 0;
}

uint16_t item_count(recomp::Context& c) {
    const uint32_t manager = c.read32(0x10411C);
    return manager >= 0x110000 && manager < 0x120000 ? c.read16(manager + 0x10) : 0;
}

uint32_t personal_sword(recomp::Context& c, unsigned seat) {
    auto& m = c.mikhail_controls[seat];
    const uint32_t object = m.personal_sword <= item_count(c) ? sword_object(c, m.personal_sword) : 0;
    // The cached allocation belongs to this seat until actor/pool reset.
    // Native release paths may be in the middle of changing its owner byte.
    if (!object || c.read16(object + 0x54) != m.personal_sword) return 0;
    return object;
}

void adopt_personal_sword(recomp::Context& c, uint32_t player, unsigned seat) {
    auto& m = c.mikhail_controls[seat];
    if (m.personal_sword || m.sword_sheathed) return;
    // Old DIY states predate the identity field. Only adopt an already-held,
    // owned sword, never an unowned ground prop with the same descriptor.
    for (uint32_t hand = 0; hand < 4; hand += 2) {
        const uint16_t id = c.read16(player + kHeldItems + hand);
        const uint32_t object = id <= item_count(c) ? sword_object(c, id) : 0;
        if (object && (c.read32(object) & 0x20000) && c.read8(object + 0x57) == seat) {
            m.personal_sword = id;
            return;
        }
    }
}

void remove_sword_reference(recomp::Context& c, uint32_t player, uint16_t id) {
    for (uint32_t hand = 0; hand < 4; hand += 2) {
        if (c.read16(player + kHeldItems + hand) != id) continue;
        c.write16(player + kHeldItems + hand, 0);
        const uint8_t flag = hand ? 1 : 2;
        c.write8(player + kHeldHandFlags, static_cast<uint8_t>(c.read8(player + kHeldHandFlags) & ~flag));
    }
    if (!c.read32(player + kHeldItems)) c.write32(player + kHeldAttackData, 0);
}

void retire_personal_sword(recomp::Context& c, unsigned seat) {
    auto& m = c.mikhail_controls[seat];
    const uint32_t object = personal_sword(c, seat);
    if (object) {
        c.write32(object, 0);
        c.write8(object + 0x57, 0xFF);
        remove_sword_reference(c, kPlayerBase + seat * kPlayerStride, m.personal_sword);
    }
    m.personal_sword = m.parked_sword = m.sword_companion = 0;
    m.parked_sword_flags = 0;
}

bool sword_owner_present(recomp::Context& c, unsigned seat) {
    const uint32_t player = kPlayerBase + seat * kPlayerStride;
    // Continue/entry actors exist before their gameplay-active bit is set.
    return mikhail_seat(c, seat) && c.read32(player) != 0 &&
           c.read32(player + kActorProfile) == kMikhailProfile;
}

bool has_pickup(recomp::Context& c, uint32_t player);

uint32_t held_pickup(recomp::Context& c, uint32_t player, unsigned seat) {
    for (uint32_t hand = 0; hand < 4; hand += 2) {
        const uint16_t id = c.read16(player + kHeldItems + hand);
        if (!id || id == c.mikhail_controls[seat].personal_sword || id > item_count(c)) continue;
        const uint32_t object = kItemObjects + id * kItemObjectSize;
        if ((c.read32(object) & 0x20000) && c.read8(object + 0x57) == seat) return object;
    }
    return 0;
}

bool native_other_hand_item(recomp::Context& c, uint32_t object) {
    const uint32_t descriptor = c.read32(object + 4);
    if (descriptor < 0xFF800000) return false;
    const uint32_t kind = c.read32(descriptor + 0x3C);
    // Knife and pipe have native right/left attack and throw branches.
    // A one-hand pickup alone does not qualify a two-hand/fixed-hand attack.
    return kind == 4 || kind == 8;
}

void sword_attack_class(recomp::Context& c, uint32_t player, unsigned seat, uint16_t action) {
    const uint32_t pickup = held_pickup(c, player, seat);
    if (action == kMikhailThankYou && c.mikhail_controls[seat].appeal.pending)
        c.write32(player + kHeldAttackData, 4);
    else if (pickup)
        c.write32(player + kHeldAttackData, c.read32(c.read32(pickup + 4) + 0x3C));
    else if (c.read32(player + kHeldItems))
        c.write32(player + kHeldAttackData, 4);
}

bool sync_personal_sword(recomp::Context& c, uint32_t player, unsigned seat, uint16_t next_action = 0) {
    adopt_personal_sword(c, player, seat);
    auto& m = c.mikhail_controls[seat];
    const uint32_t object = personal_sword(c, seat);
    if (!object || !c.read32(object)) return true; // sheathed, retired, or not allocated yet
    const bool second = (c.read32(player) & 0x02000000u) != 0;
    const uint32_t slot = player + kHeldItems + (second ? 2 : 0);
    const uint16_t occupying = c.read16(slot);
    const uint8_t flag = second ? 1 : 2;
    const uint8_t other_flag = second ? 2 : 1;
    const uint32_t other_slot = player + kHeldItems + (second ? 0 : 2);
    const uint32_t pickup = held_pickup(c, player, seat);
    if (pickup && native_other_hand_item(c, pickup) && c.read8(pickup + 0x58) != c.read8(object + 0x58))
        m.sword_companion = c.read16(pickup + 0x54);
    if (occupying && occupying != m.personal_sword) {
        if (!pickup || occupying != m.sword_companion || !native_other_hand_item(c, pickup) ||
            c.read8(object + 0x58) == flag) return false;
        // Preserve each native action's logical hand through a whole-model
        // mirror. Never turn a fixed-hand weapon into an invented other-hand move.
        remove_sword_reference(c, player, m.personal_sword);
        c.write16(other_slot, occupying);
        c.write8(pickup + 0x58, other_flag);
    } else {
        remove_sword_reference(c, player, m.personal_sword);
    }
    c.write16(slot, m.personal_sword);
    c.write8(player + kHeldHandFlags, static_cast<uint8_t>(flag | (c.read16(other_slot) ? other_flag : 0)));
    c.write8(object + 0x58, flag);
    c.write32(object, c.read32(object) | 0x20000u);
    sword_attack_class(c, player, seat, next_action ? next_action : c.read16(player + kAction));
    return true;
}

bool has_pickup(recomp::Context& c, uint32_t player) {
    const unsigned seat = (player - kPlayerBase) / kPlayerStride;
    for (uint32_t hand = 0; hand < 4; hand += 2) {
        const auto id = c.read16(player + kHeldItems + hand);
        if (id && id != c.mikhail_controls[seat].personal_sword) return true;
    }
    return false;
}

void restore_sword(recomp::Context& c, uint32_t player, recomp::Context::MikhailControls& controls) {
    if (!c.read16(player + 0x3F02) || c.read8(0x10400A) != 7) return;
    const unsigned seat = (player - kPlayerBase) / kPlayerStride;
    const bool second = (c.read32(player) & 0x02000000u) != 0;
    const uint16_t occupying = c.read16(player + kHeldItems + (second ? 2 : 0));
    if (occupying) return;
    const uint32_t pickup = held_pickup(c, player, seat);
    if (pickup && (!native_other_hand_item(c, pickup) || c.read8(pickup + 0x58) != (second ? 2 : 1))) return;
    const uint8_t tick = static_cast<uint8_t>(c.read32(0x1000A8));
    if (static_cast<uint8_t>(tick - controls.sword_retry) < 32) return;
    controls.sword_retry = tick;

    // The scene script can clear all props after the fighters have been loaded.
    // Recreate the sword through the same native allocator and hand attachment.
    const auto saved = c.set_aside();
    const auto* entry = c.entered;
    uint32_t sword = controls.personal_sword;
    const uint32_t parked = personal_sword(c, seat);
    if (parked) {
        c.write32(parked, controls.parked_sword_flags ? controls.parked_sword_flags : 0x42028400u);
        c.write8(parked + 0x57, static_cast<uint8_t>(seat));
    } else {
        c.cpu.gpr[3] = kBossSwordType;
        c.call(kAllocateWeapon);
        sword = c.cpu.gpr[3];
    }
    controls.parked_sword = 0;
    if (sword && sword <= kMaxItemObject) {
        controls.personal_sword = static_cast<uint16_t>(sword);
        c.cpu.gpr[3] = player + 0x0C; // the attachment takes a record with position at +4
        c.cpu.gpr[4] = second ? 0 : sword;
        c.cpu.gpr[5] = second ? sword : 0;
        c.call(kEquipWeapons);
    }
    // Keep the live game clock and scheduler; only the interrupted guest
    // instruction's registers and intra-function return state need restoring.
    c.cpu = saved.cpu;
    c.returned_to = saved.returned_to;
    c.resume_at = saved.resume_at;
    c.entered = entry;
    sync_personal_sword(c, player, static_cast<unsigned>((player - kPlayerBase) / kPlayerStride));
}

void update_sword(recomp::Context& c, uint32_t player, unsigned seat) {
    adopt_personal_sword(c, player, seat);
    auto& controls = c.mikhail_controls[seat];
    bool held = !(c.bus.inputs.controls2 & kSwordControl);
    if (c.mikhail_linked) {
        const uint32_t record = c.read32(0x140018 + seat * 4);
        if (record < 0x140000 || record >= 0x145000) return;
        held = ((c.read32(record + 0x104) >> 16) & kSwordControl) != 0;
    }
    const bool pressed = held && !controls.sword_button;
    controls.sword_button = held;
    if (!c.read16(player + 0x3F02) || c.read8(0x10400A) != 7) return;
    const auto tick = static_cast<uint8_t>(c.read32(0x1000A8));
    if (pressed) {
        controls.sword_sheathed = !controls.sword_sheathed;
        controls.sword_retry = static_cast<uint8_t>(tick - 32);
    }
    // Finish the active attack with its current weapon before changing hands.
    if (c.read16(player + kAction) != kIdle &&
        !(c.read32(player + kActionFlags) & (kIdleFlag | kWalkFlag))) return;
    if (!controls.sword_sheathed) {
        restore_sword(c, player, controls);
        return;
    }
    bool removed = false;
    for (uint32_t hand = 0; hand < 4; hand += 2) {
        const auto id = c.read16(player + kHeldItems + hand);
        const uint32_t object = id == controls.personal_sword ? personal_sword(c, seat) : 0;
        if (!object) continue;
        removed = true;
        controls.parked_sword = id;
        controls.parked_sword_flags = c.read32(object);
        c.write32(object, 0);
        c.write16(player + kHeldItems + hand, 0);
        const auto flag = hand ? 1u : 2u;
        c.write8(player + kHeldHandFlags, static_cast<uint8_t>(c.read8(player + kHeldHandFlags) & ~flag));
    }
    if (removed && !c.read32(player + kHeldItems)) c.write32(player + kHeldAttackData, 0);
}

void mikhail_appeal_sound(recomp::Context& c, unsigned seat, bool stop) {
    const uint32_t command = mikhail_thank_you_command(seat, stop);
    for (int shift : {16, 8, 0})
        c.bus.midi_out().push_back({static_cast<uint8_t>(command >> shift), c.cycles()});
}

// Only the DIY social motion uses this configuration. The ROM and shared
// animation, collision and damage routines remain unchanged.
void update_mikhail_thank_you(recomp::Context& c, uint32_t player, uint8_t controls, uint8_t elapsed,
                             bool first, MikhailAppeal& appeal) {
    if (elapsed && (controls & kDirections)) {
        // Same camera-relative eight-way direction table as the native input script.
        const uint16_t offset = c.read16(0x8FFE0 + ((controls >> 4) * 2));
        if (offset != 0x7FFF) {
            const uint16_t target = offset + c.read16(player + 0x3334);
            const uint16_t facing = c.read16(player + 0x2A);
            const int delta = static_cast<int16_t>(target - facing);
            const int step = 0x600 * elapsed; // native lever rotation step (0x248BC)
            c.write16(player + 0x2A, facing + std::clamp(delta, -step, step));
        }
    }
    const unsigned seat = (player - kPlayerBase) / kPlayerStride;
    const uint32_t sword = personal_sword(c, seat);
    if (!sword || !c.read32(sword)) return;
    if (first) {
        // Read the actual ordinary sword opener (096D), including its damage,
        // from this ROM, rather than inventing a second set of combat values.
        const uint32_t descriptor = c.read32(0xFFAD0000 + 0x096D * 4);
        const uint32_t attack = descriptor + 20; // native descriptor's opcode 04
        if (c.read8(attack) != 4) return;
        for (unsigned i = 0; i < 4; ++i) c.write8(player + 0x1E20 + i, c.read8(attack + 1 + i));
        c.write8(player + 0x1E23, c.read8(attack + 11));
        c.write32(player + 0x1E24, c.read32(attack + 4));
        c.write16(player + 0x1E28, c.read16(attack + 8));
        c.write8(player + 0x1E4F, c.read8(attack + 10));
        // Match the hit limbs to the same mirror chosen for the sword hand.
        if (c.read32(player) & 0x02000000u) c.write8(player + 0x1E20, 6);
        // Initialize the native attack sequence once. Its target cooldowns must
        // not be reset each frame, or a single gesture could hit repeatedly.
        c.write16(player + 0x32DC, c.read16(player + 0x32DC) + 1);
        for (unsigned i = 0; i < 20; ++i) c.write8(player + 0x1BEC + i, 0);
    }
    c.write32(player + kActionFlags, c.read32(player + kActionFlags) | 0x00800000u);
    for (unsigned i = 0; i < 20; ++i)
        if (appeal.hit_targets & (1u << i)) c.write8(player + 0x1BEC + i, 0xFF);
}

void queue_mikhail_attack(recomp::Context& c, uint32_t player) {
    const unsigned seat = (player - kPlayerBase) / kPlayerStride;
    auto& m = c.mikhail_controls[seat];
    // Use the logic clock shared with linked input records. The display
    // wait clears the vblank byte at 0x100038 after synchronization.
    const uint8_t tick = static_cast<uint8_t>(c.read32(0x1000A8));
    const uint8_t elapsed = tick - m.tick;
    const uint16_t action = c.read16(player + kAction);
    uint8_t controls = static_cast<uint8_t>(~c.bus.inputs.controls);
    if (c.mikhail_linked) {
        // The game's link has already chosen the current input record for
        // each seat, including this cabinet's own seat (0x550E0, 0x5C3C0).
        const uint32_t record = c.read32(0x140018 + seat * 4);
        if (record < 0x140000 || record >= 0x145000) return;
        controls = static_cast<uint8_t>(c.read32(record + 0x104) >> 8);
    }
    const uint8_t held = controls & kAttackButtons;
    const uint8_t pressed = held & ~m.held;
    const uint8_t released = m.held & ~held;
    m.tick = tick;
    m.held = held;
    const bool armed = has_pickup(c, player);
    const auto age = [elapsed](uint8_t n) {
        return static_cast<uint8_t>(n > elapsed ? n - elapsed : 0);
    };
    m.beat_buffer = age(m.beat_buffer);
    m.combo_age = age(m.combo_age);
    if (!m.combo_age) m.combo = 0;

    // This is before the guest consumes its queued action for the frame.
    // The guest also queues attacks on its own, so clear its entry when we
    // own the input, and reset its progress byte when replacing an action.
    const auto queue = [&](uint32_t move) {
        c.write32(player + kQueuedAction, move);
        c.write8(player + 0x6C, 0);
    };
    const uint16_t animation_frame = c.read16(player + kAction + 2);
    auto& appeal = m.appeal;
    const bool thank_you = appeal.sample(controls, elapsed, pressed == kBeatButton);
    if (appeal.pending) {
        if (action == kMikhailThankYou) {
            update_mikhail_thank_you(c, player, controls, elapsed, !appeal.entered, appeal);
            appeal.entered = true;
            if (!appeal.spoken && animation_frame >= kMikhailThankYouVoiceFrame) {
                mikhail_appeal_sound(c, seat, false);
                appeal.spoken = true;
            }
            if (animation_frame > kMikhailThankYouEnd) {
                queue(kIdle);
            } else if ((c.read32(player + kQueuedAction) >> 24) == 1) {
                // The ordinary idle fallback must not replace this long social motion.
                c.write32(player + kQueuedAction, 0);
            }
            return;
        }
        appeal.pending_age = static_cast<uint8_t>(std::min(255, int(appeal.pending_age) + elapsed));
        if (appeal.entered || appeal.pending_age > 3) {
            if (appeal.spoken) mikhail_appeal_sound(c, seat, true);
            appeal.pending = appeal.entered = appeal.spoken = false;
            appeal.pending_age = 0;
        } else return;
    }
    const uint32_t appeal_flags = c.read32(player + kActionFlags);
    if (thank_you && (action == kIdle || (appeal_flags & (kIdleFlag | kWalkFlag))) &&
        !(appeal_flags & kRunFlag)) {
        // Keep native mirroring; the personal weapon follows the final pose hand.
        queue(kMikhailThankYou);
        appeal.hit_targets = 0;
        appeal.pending = true;
        appeal.entered = appeal.spoken = false;
        appeal.pending_age = 0;
        m.charge = m.charge_move = m.beat_buffer = m.combo = m.combo_age = 0;
        return;
    }

    if (armed) {
        // The ordinary item's existing native input script owns its attacks.
        m.charge = m.charge_move = m.beat_buffer = m.combo = m.combo_age = 0;
        return;
    }

    if (m.charge_move) {
        if (m.charge_move == 1 && action == kWindup) {
            if (animation_frame >= 8) {
                queue(kSword);
                m.charge_move = 2;
            }
            return;
        }
        if (m.charge_move == 2 && action == kSword) {
            // This attack's native contact flag can be set before the HP
            // store (including a finish on an enemy with less HP left).
            m.hit = m.hit || (c.read32(player + 0x4C) & 0x40000000u);
            if (animation_frame >= 40) {
                if (m.hit) queue(kFire);
                m.charge_move = 0;
            }
            return;
        }
        m.charge_move = 0;
    }

    const uint32_t flags = c.read32(player + kActionFlags);
    const uint32_t queued = c.read32(player + kQueuedAction);
    const bool running = (flags & kRunFlag) || (queued & 0xFF000000u) == kDashCommand;
    const bool can_release = action == kIdle || (flags & kWalkFlag) || (armed && (flags & kIdleFlag));

    if ((held == kChargeButton || released == kChargeButton) && running) {
        // Keep the native dash, and require a fresh press after it cancels
        // the charge. Continuing to hold Charge must not start over.
        m.charge = 0;
        return;
    }
    if (held == kChargeButton) {
        if (pressed & kChargeButton) m.charge = 1;
        else if (m.charge) m.charge = static_cast<uint8_t>(std::min(60, m.charge + elapsed));
        // The native fallback can queue a half-turn even with no target.
        // Suppress Charge attacks here and leave movement/reactions intact.
        if (queued == kNativeChargeTurn ||
            (can_release && (queued == kChargeQuick || (armed && queued && queued <= 0x1FFF)))) queue(0);
        return;
    }
    if ((released & kChargeButton) && m.charge) {
        const uint8_t charge = m.charge;
        m.charge = 0;
        if (held || !can_release) return;
        m.combo = m.combo_age = m.beat_buffer = 0;
        if (charge >= kFullChargeTicks) {
            queue(kWindup);
            m.charge_move = 1;
            m.hit = false;
        } else {
            if (charge >= kMiddleChargeTicks) queue(kChargeMiddle);
            else if (charge >= kShortChargeTicks) queue(kChargeShort);
            else queue(kChargeQuick);
        }
        return;
    }
    m.charge = 0;

    // The native Shift stance can start the rear attack after Beat has
    // already been released. Check the stance as well as the held buttons.
    const bool shift_beat = held == (kShiftButton | kBeatButton) || action == kShiftStance;
    if (shift_beat && !(controls & kDirections) && queued == kNativeShiftBeatTurn) {
        queue(kForwardShiftBeat);
        m.beat_buffer = m.combo = m.combo_age = 0;
        return;
    }

    if (armed) {
        m.beat_buffer = m.combo = m.combo_age = 0;
        return;
    }

    if (pressed == kBeatButton && held == kBeatButton) m.beat_buffer = 26;
    const bool following = m.combo && action == kBeatChain[m.combo - 1] && animation_frame >= 20;
    if (!m.beat_buffer || (action != kIdle && !following)) return;
    queue(kBeatChain[m.combo]);
    m.beat_buffer = 0;
    m.combo = (m.combo + 1) % 3;
    m.combo_age = 65;
}

bool can_select_mikhail(const recomp::Context& c) {
    return !(c.bus.inputs.controls2 & kMikhailAccountControl);
}

void play_selection_cursor_sound(recomp::Context& c) {
    constexpr uint32_t queue_sound = 0x5830;
    constexpr uint32_t cursor_sound = 0xA01833;
    const auto saved = c.set_aside();
    const auto* entry = c.entered;
    c.cpu.gpr[3] = cursor_sound;
    c.call(queue_sound);
    // Keep the queued sound and elapsed guest cycles, then resume the move.
    c.cpu = saved.cpu;
    c.returned_to = saved.returned_to;
    c.resume_at = saved.resume_at;
    c.entered = entry;
}

void mikhail_hook(recomp::Context& c, uint32_t pc) {
    if (pc == kCommitFighter || pc == kCommitContinue) {
        c.diy_art_choice_known = true;
        c.diy_art_choice_mikhail = c.mikhail_cursor && can_select_mikhail(c);
    }
    if (pc == kClearHook) {
        int columns = 0, rows = 0;
        if (layer_of(c, c.cpu.gpr[3], columns, rows) == 2) c.diy_entry_art_seen = false;
    }
    // Observe existing native entry draws without altering their timing or data.
    if (pc == kDrawArcadePicture && c.cpu.lr == 0x12EB0) {
        c.diy_entry_art_seen = true;
        c.diy_entry_art_cycle = c.cycles();
    }
    if (pc == kDrawHook && c.cpu.gpr[26] >= 62 && c.cpu.gpr[27] >= 40) {
        const auto map = c.cpu.gpr[23];
        if (map < 0x39 || map > 0x3C) c.diy_entry_art_seen = false;
    }


    if (pc == 0x3A98C) {
        const uint32_t player = c.cpu.gpr[14];
        if (!is_player(player)) return;
        const unsigned seat = (player - kPlayerBase) / kPlayerStride;
        const uint32_t sword = personal_sword(c, seat);
        if (!sword_owner_present(c, seat) || !sword || !c.read32(sword)) return;
        const uint16_t target = c.read16(player + 0x349E);
        if (!target || target > item_count(c)) return;
        const uint32_t object = kItemObjects + target * kItemObjectSize;
        const uint32_t descriptor = c.read32(object + 4);
        const uint32_t kind = c.read32(descriptor + 0x3C);
        if (kind == 0x800) return; // native consumables do not reserve a hand
        const uint8_t requested = c.read8(player + 0x1E6B);
        if (!native_other_hand_item(c, object) || (requested & c.read8(sword + 0x58)))
            c.cpu.gpr[4] &= ~1u; // native pickup precondition fails; nothing is dropped
        return;
    }
    if (pc == 0x39BDC) { // before native item-pool reuse
        for (unsigned seat = 0; seat < 4; ++seat) retire_personal_sword(c, seat);
        return;
    }
    if (pc == 0x1E3D8 && is_player(c.cpu.gpr[14])) {
        retire_personal_sword(c, (c.cpu.gpr[14] - kPlayerBase) / kPlayerStride);
        return;
    }
    if (pc == 0x3A2C0 || pc == 0x3A5AC || pc == 0x3AF24 || pc == 0x3B0B0) {
        const uint32_t object = c.cpu.gpr[31];
        for (unsigned seat = 0; seat < 4; ++seat) {
            if (!object || object != personal_sword(c, seat)) continue;
            if (!sword_owner_present(c, seat)) {
                retire_personal_sword(c, seat);
                if (pc == 0x3A5AC) c.cpu.gpr[28] = 0;
            } else if (pc == 0x3A2C0) {
                // Only this personal prop ignores the holder's release request.
                // The actor's actual reaction/death flags stay unchanged.
                c.cpu.gpr[3] &= ~0x04000000u;
            } else if (pc == 0x3AF24 || pc == 0x3B0B0) {
                // Do not select this sword for a throw or collision release.
                c.cpu.gpr[3] &= ~0x400u;
            } else if (c.read32(object)) {
                // Keep a native lifetime pass from exposing a ground sword.
                c.cpu.gpr[28] |= 0x42028400u; // native sword descriptor + held state
                c.write8(object + 0x57, static_cast<uint8_t>(seat));
                c.write16(object + 0x52, 0xFFFF);
            }
            return;
        }
        return;
    }
    if (pc == 0x3D9A4 || pc == 0x3DA40) {
        const uint32_t player = c.cpu.gpr[14];
        if (is_player(player)) {
            const unsigned seat = (player - kPlayerBase) / kPlayerStride;
            if (personal_sword(c, seat) && c.cpu.gpr[3] == c.mikhail_controls[seat].personal_sword) {
                if (!sword_owner_present(c, seat)) retire_personal_sword(c, seat);
                // The native zero-ID early return leaves every held field intact.
                c.cpu.gpr[3] = 0;
            }
        }
        return;
    }
    if (pc == 0x1A804) {
        return;
    }
    // Keep the fifth fighter on the wire. The native cabinet previews only
    // have four IDs, so give their picture cache White's valid resources.
    // The linked roster, checkpoint and fighter palette keep their own IDs.
    constexpr uint32_t local_fighter_pictures = 0x8F49C;
    constexpr uint32_t other_fighter_pictures = 0x8F5C8;
    if (pc == kLinkGroupCopyChoice) {
        if (c.cpu.gpr[5] == kMikhailChoice) c.cpu.gpr[5] = kWhite;
        return;
    }
    if (pc == kLoadArcadePicture || pc == kDrawArcadePictureAt) {
        const auto caller = c.cpu.lr;
        const bool local_preview = (pc == kLoadArcadePicture && (caller == 0x128B4 || caller == 0x16388)) ||
                                   (pc == kDrawArcadePictureAt && caller == 0x129D0);
        if (local_preview && c.read8(kLocalFighterChoice) == kMikhailChoice) {
            const auto picture = c.read16(local_fighter_pictures + 2 * kWhite);
            c.cpu.gpr[pc == kLoadArcadePicture ? 4 : 5] = picture;
        }
        return;
    }
    if (pc == kDrawArcadePicture) {
        if (c.cpu.lr == 0x162A8 && c.cpu.gpr[23] < 4) {
            const auto record = c.read32(kFighterRecords + (c.cpu.gpr[23] + 1) * 4);
            if (c.read8(record + 0x25) == kMikhailChoice)
                c.cpu.gpr[4] = c.read16(other_fighter_pictures + 2 * kWhite);
        }
        return;
    }
    if (pc == kLoopTop) {
        // A fatal hit can remove an actor before its action hook runs again.
        // Stop that seat's voice from the main loop as well as the action hook.
        for (unsigned seat = 0; seat < c.mikhail_controls.size(); ++seat) {
            const uint32_t player = kPlayerBase + seat * kPlayerStride;
            if (sword_owner_present(c, seat)) adopt_personal_sword(c, player, seat);
            else if (c.mikhail_controls[seat].personal_sword) retire_personal_sword(c, seat);
            auto& appeal = c.mikhail_controls[seat].appeal;
            const uint32_t actor = kPlayerBase + seat * kPlayerStride;
            if (appeal.entered && appeal.spoken &&
                (!c.read32(actor) || c.read16(actor + kAction) != kMikhailThankYou)) {
                mikhail_appeal_sound(c, seat, true);
                appeal.spoken = false;
                if (!c.read32(actor)) {
                    appeal.pending = appeal.entered = false;
                    appeal.pending_age = 0;
                }
            }
        }
        if (!can_select_mikhail(c)) c.mikhail_cursor = false;
        // Keep the fifth ID in circulation while a choice is being applied.
        // Once in play, the native late-join handshake needs a roster ID it
        // knows. The checkpoint supplies Mikhail's identity to the newcomer.
        constexpr uint32_t continue_flags = 0x380;
        if (c.mikhail_linked && c.mikhail_fighters && c.read8(kLocalFighterChoice) == kMikhailChoice &&
            c.read32(0x104008) == 0x07090709 && !(c.read32(0x106004) & continue_flags)) {
            const uint32_t player = c.read32(kLocalPlayer);
            if (is_player(player) && mikhail_seat(c, (player - kPlayerBase) / kPlayerStride) &&
                c.read32(player + kActorProfile) == kMikhailProfile)
                c.write8(kLocalFighterChoice, kWhite);
        }
        return;
    }
    if (pc == kSpawnFighterChoice) {
        const auto record_index = c.cpu.gpr[3];
        const auto seat = c.cpu.gpr[18];
        if (record_index < 5 && seat < 4) {
            const auto record = c.read32(kFighterRecords + record_index * 4);
            if (record < 0x140000 || record >= 0x145000) return;
            const auto choice = c.read8(record + 0x25);
            if (choice == kMikhailChoice) {
                c.mikhail_fighters |= static_cast<uint8_t>(1u << seat);
                // The game's stage-entry resources only have four player entries.
                // Keep its native placeholder distinct from the synchronized choice above.
                c.write8(record + 0x25, kWhite);
            } else if (choice < kMikhailChoice) {
                c.mikhail_fighters &= static_cast<uint8_t>(~(1u << seat));
            }
        }
        return;
    }
    if (pc == kSaveCheckpointFighter) {
        // The area snapshot can be the first roster a joining cabinet gets.
        // Carry the logical fighter instead of its placeholder actor ID.
        const uint32_t player = c.cpu.gpr[17];
        if (is_player(player) && mikhail_seat(c, (player - kPlayerBase) / kPlayerStride))
            c.write8(c.cpu.gpr[19] + 20, kMikhailChoice);
        return;
    }
    if (pc == kRestoreFighterChoice) {
        // A cabinet joining mid-game loads the area's saved roster rather
        // than entering from the initial selection or Continue hooks.
        const uint32_t seat = c.cpu.gpr[4];
        if (seat >= 4 || c.cpu.gpr[6] != kMikhailChoice) return;
        c.mikhail_fighters |= static_cast<uint8_t>(1u << seat);
        c.cpu.gpr[6] = kWhite;
        // The actor factory consumes the same checkpoint entry later.
        c.write8(c.cpu.gpr[3] + 20, kWhite);
        const uint32_t record = c.read32(kFighterRecords + (seat + 1) * 4);
        if (record >= 0x140000 && record < 0x145000 && c.read8(record + 0x25) == kMikhailChoice)
            c.write8(record + 0x25, kWhite);
        return;
    }
    if (pc == kApplyContinueChoice) {
        const auto player = c.cpu.gpr[21];
        const auto record = c.cpu.gpr[16];
        if (!is_player(player) || record < 0x140000 || record >= 0x145000) return;
        const auto choice = c.read8(record + 0x25);
        if (choice > kMikhailChoice) return;
        const auto seat = (player - kPlayerBase) / kPlayerStride;
        const auto mask = static_cast<uint8_t>(1u << seat);
        const bool was_mikhail = (c.mikhail_fighters & mask) != 0;
        const bool now_mikhail = choice == kMikhailChoice;
        retire_personal_sword(c, seat);
        if (now_mikhail) {
            c.mikhail_fighters |= mask;
            c.write8(record + 0x25, kWhite);
        } else {
            c.mikhail_fighters &= static_cast<uint8_t>(~mask);
        }
        const bool sheathed = was_mikhail && now_mikhail && c.mikhail_controls[seat].sword_sheathed;
        c.mikhail_controls[seat] = {};
        c.mikhail_controls[seat].sword_sheathed = sheathed;
        // White and Mikhail use the same native slot. Force its costume
        // upload when their identities change, even if the slot stays White.
        if (was_mikhail != now_mikhail) c.cpu.gpr[23] = 0xFF;
        return;
    }
    if (pc == kOpenFighterSelect) {
        c.mikhail_cursor = false;
        return;
    }
    if (pc == kOpenContinueSelect) {
        // The arcade already preselects the old fighter's native slot.
        // Recover the actual fighter when that slot was used by Mikhail.
        const uint32_t player = c.read32(kLocalPlayer);
        c.mikhail_cursor = can_select_mikhail(c) && is_player(player) &&
            (c.mikhail_fighters & (1u << ((player - kPlayerBase) / kPlayerStride)));
        if (c.mikhail_cursor) c.write8(kContinueCursor, kWhite);
        return;
    }
    if (pc == kMoveContinueCursor) {
        if (!can_select_mikhail(c)) {
            c.mikhail_cursor = false;
            return;
        }
        const auto input = c.cpu.gpr[17];
        const bool right = (input & 0x4000) != 0;
        const bool left = !right && (input & 0x8000) != 0;
        const auto wrapped = c.cpu.gpr[18];
        if (c.mikhail_cursor) {
            if (left || right) c.mikhail_cursor = false;
            c.cpu.gpr[18] = c.mikhail_cursor ? kWhite : (right ? 0 : 3);
        } else if ((right && wrapped == 0) || (left && wrapped == 3)) {
            c.mikhail_cursor = true;
            // Keep the arcade's animated border on White's cell for either
            // entrance. The fifth ID never indexes the native picture table.
            c.cpu.gpr[18] = kWhite;
        }
        if (c.cpu.gpr[18] != wrapped)
            c.write8(kContinueCursor, static_cast<uint8_t>(c.cpu.gpr[18]));
        return;
    }
    if (pc == kCommitContinue) {
        if (can_select_mikhail(c) && c.mikhail_cursor) c.write8(kLocalFighterChoice, kMikhailChoice);
        c.mikhail_cursor = false;
        return;
    }
    if (pc == kQueueContinueName) {
        if (c.read8(kLocalFighterChoice) == kMikhailChoice)
            c.cpu.gpr[3] = kMikhailAnnouncerCommand;
        return;
    }
    if (pc == kMoveFighterCursor) {
        if (!can_select_mikhail(c)) {
            c.mikhail_cursor = false;
            return;
        }
        const bool was_on_extra_page = c.mikhail_cursor;
        const auto choice = c.cpu.gpr[17];
        const auto directions = c.cpu.gpr[16] & 0xF000;
        // This is the order used by the arcade's 2x2 movement table.
        const auto direction = 0x8000u >> std::countl_zero(static_cast<uint16_t>(directions));
        if (c.mikhail_cursor) {
            if (direction == 0x8000 || direction == 0x2000) c.mikhail_cursor = false;
            c.cpu.gpr[3] = 0;
        } else if (choice < 4) {
            constexpr std::array<uint32_t, 4> outside{
                0xA000, // Spike: left / up
                0x5000, // White: right / down
                0x6000, // Linda: right / up
                0x9000, // Tenshin: left / down
            };
            if (outside[choice] & direction) {
                c.mikhail_cursor = true;
                c.cpu.gpr[3] = 0;
            }
        }
        if (c.mikhail_cursor != was_on_extra_page) play_selection_cursor_sound(c);
        return;
    }
    if (pc == kQueueSelectionName && c.mikhail_cursor && can_select_mikhail(c)) {
        // Replace only the native name command; the other confirmation
        // sounds and timing still go through the original queue.
        c.cpu.gpr[3] = kMikhailAnnouncerCommand;
        return;
    }
    if (pc == kCommitFighter && c.mikhail_cursor) {
        if (!can_select_mikhail(c)) {
            c.mikhail_cursor = false;
            return;
        }
        // r7 is the choice copied to the roster. The selection object's
        // slot must stay in the original four-entry model and animation tables.
        c.cpu.gpr[7] = kMikhailChoice;
        return;
    }
    if (pc == kCostumeCompareWaiting || pc == kCostumeCompareAssigned) {
        // Both native paths load the contender's 8-bit fighter ID and
        // compare it to r19 immediately after this hook. Make White and
        // Mikhail separate groups without altering either resource record.
        constexpr uint32_t no_match = 0x100;
        auto& fighter = c.cpu.gpr[19];
        if (fighter == kWhite || fighter == no_match) {
            const bool requested = mikhail_seat(c, c.cpu.gpr[22] - 1);
            const bool contender = mikhail_seat(c, c.cpu.gpr[18] - 1);
            fighter = requested == contender ? kWhite : no_match;
        }
        return;
    }
    if (pc == kUploadCharacterTexture) {
        if (c.mikhail_fighters) recolour_queued_mikhail_texture(c);
        return;
    }
    if (pc == kCopyCharacterTexture) {
        if (c.mikhail_fighters) redirect_white_texture(c);
        return;
    }
    const uint32_t player = c.cpu.gpr[14];
    if (pc == kSpikeoutDamageStore) {
        // Direct attack damage carries the attacker's hit data (+0x1A18)
        // in r9. Confirm this phase only when that hit actually removed HP.
        const uint32_t attacker = c.cpu.gpr[9] - 0x1A18;
        if (is_player(attacker) && c.read16(attacker + kAction) == kMikhailThankYou &&
            c.read32(attacker + kActorProfile) == kMikhailProfile &&
            static_cast<uint16_t>(c.cpu.gpr[17]) < c.read16(player + 0x3F02)) {
            auto& appeal = c.mikhail_controls[(attacker - kPlayerBase) / kPlayerStride].appeal;
            const unsigned target = c.read8(player + 0x72);
            if (appeal.entered && target < 20) appeal.hit_targets |= 1u << target;
        }
        if (is_player(attacker) && c.read16(attacker + kAction) == kSword &&
            static_cast<uint16_t>(c.cpu.gpr[17]) < c.read16(player + 0x3F02))
            c.mikhail_controls[(attacker - kPlayerBase) / kPlayerStride].hit = true;
        return;
    }
    if (!is_player(player)) return;
    const auto seat = (player - kPlayerBase) / kPlayerStride;
    const bool selected = (c.mikhail_fighters & (1u << seat)) != 0;
    if (pc == kAllocatePrimaryReturn && selected && sword_object(c, static_cast<uint16_t>(c.cpu.gpr[3]))) {
        c.mikhail_controls[seat].personal_sword = static_cast<uint16_t>(c.cpu.gpr[3]);
    } else if ((pc == 0x20B90 || pc == 0x62AF4 || pc == 0x3AE60 || pc == kRunAction) && selected &&
               c.read32(player + kActorProfile) == kMikhailProfile) {
        sync_personal_sword(c, player, seat,
            pc == 0x20B90 ? static_cast<uint16_t>(c.cpu.gpr[29] & 0x1FFFu) : 0);
        if (pc == kRunAction && (c.mikhail_linked || c.read32(kLocalPlayer) == player))
            queue_mikhail_attack(c, player);
    } else if (pc == kAllocateWeapon && c.cpu.lr == kAllocatePrimaryReturn && c.cpu.gpr[3] == 0 &&
        selected && !c.mikhail_controls[seat].sword_sheathed) {
        c.cpu.gpr[3] = kBossSwordType;
    } else if (pc == kLoadProfile && selected && c.read8(player + kActorId) == kWhite) {
        c.write8(player + kActorId, kFinalMikhail);
    } else if (pc == kProfileLoaded && c.read8(player + kActorId) == kFinalMikhail) {
        c.write8(player + kActorId, kWhite);
    } else if ((pc == kSelectExpression || pc == kSelectDefaultFace) &&
               c.read32(player + kActorProfile) == kMikhailProfile) {
        // The face selector uses the roster ID even after loading Mikhail's
        // model. Use his face table and skip White's knocked-out face.
        c.cpu.gpr[4] = kFinalMikhail;
        if (pc == kSelectExpression) c.cpu.set_crbit(6, true); // The selector already compared r4 against Mikhail.
    } else if ((pc == kRunAction || pc == kInputScriptSelected) &&
               c.read32(player + kActorProfile) == kMikhailProfile &&
               (c.mikhail_linked || c.read32(kLocalPlayer) == player)) {
        if (pc == kRunAction) {
            queue_mikhail_attack(c, player);
        } else {
            if (selected) update_sword(c, player, seat);
            if (has_pickup(c, player) && c.cpu.gpr[25] == kMikhailInputScript) {
                // White's script still provides native pickup-weapon strikes and throws.
                c.cpu.gpr[25] = kWhiteInputScript;
                const uint32_t pickup = held_pickup(c, player, seat);
                if (pickup) {
                    c.write32(player + kHeldAttackData, c.read32(c.read32(pickup + 4) + 0x3C));
                    // Hide only the added private weapon from the ordinary
                    // item's native hand selector. Restore from actual held IDs
                    // before the action dispatcher, including save/resume paths.
                    c.write8(player + kHeldHandFlags, c.read8(pickup + 0x58));
                }
            }
        }
    }
}

constexpr uint32_t kInitSelectionTimer = 0x4ABF8;
constexpr uint32_t kClearSelectionAt = 0x14E90;
constexpr uint32_t kFormatSelectionTimer = 0x15394;
constexpr uint32_t kSelectionTimer = 0x10400C;
constexpr int kSelectionSeconds = 20;
constexpr int kSelectionTicks = static_cast<int>(kSelectionSeconds * recomp::FrameTiming::kRefreshHz + 0.5);

void hook(recomp::Context& c, uint32_t pc) {
    if (pc == kInitSelectionTimer || pc == kClearSelectionAt || pc == kFormatSelectionTimer) {
        // Original-compatible linked rooms follow the unmodified cabinet clock.
        if (c.mikhail_linked && !c.mikhail_enabled) return;
        if (pc == kInitSelectionTimer) {
            // The next two stores seed both the gameplay clock and the
            // selection task's own presentation countdown.
            c.cpu.gpr[3] = kSelectionTicks;
        } else if (pc == kClearSelectionAt) {
            // Keep the native one-time layer clear four ticks after entry.
            constexpr uint32_t native_clear = 0x2BB;
            auto& ticks = c.cpu.gpr[3];
            if (ticks == kSelectionTicks - 4) ticks = native_clear;
            else if (ticks == native_clear) ticks = 0;
        } else {
            // The task sets r19 to zero on confirmation. Otherwise display
            // the same real seconds left on the gameplay confirmation clock.
            const auto ticks = std::max(0, static_cast<int32_t>(c.read32(kSelectionTimer)));
            if (c.cpu.gpr[19] != 0)
                c.cpu.gpr[19] = static_cast<uint32_t>(std::ceil(ticks / recomp::FrameTiming::kRefreshHz)) << 6;
        }
        return;
    }
    if (pc == kObserveTeammateBar) {
        const uint32_t seat = c.cpu.gpr[4] & 0xFF;
        if (seat < c.teammate_bar_tiles.size())
            c.teammate_bar_tiles[seat] = static_cast<uint16_t>(c.cpu.gpr[11]);
        return;
    }
    // The arcade chooses each teammate's name position even when no custom
    // fighter is present. Keep that position available to every art provider.
    if (pc == 0x1A804) {
        c.teammate_bar_tiles.fill(0);
        c.teammate_name_tiles.fill(0);
    } else if (pc == kDrawArcadePicture && c.cpu.lr == 0x1AC58) {
        const uint32_t seat = c.cpu.gpr[23];
        if (seat < c.teammate_name_tiles.size())
            c.teammate_name_tiles[seat] = static_cast<uint16_t>(c.cpu.gpr[11]);
    }
    if (c.mikhail_enabled) mikhail_hook(c, pc);
    if (pc == kLoopTop) { // (the main loop's top: a branch back to it from link_frame dropped its C++ frames)
        c.restart_landed();
        if (loop_restart && c.restart_allowed()) c.restart_at(pc, kLoopTopCycles);
        return;
    }
    if (pc == kDrawHook) draw(c);
    else if (pc == kFillHook) fill(c);
    else if (pc == kCopyHook) copy(c);
    else if (pc == kClearHook) clear(c);
    else if (pc == kPutCharHook) put_char(c);
    else if (std::find(kHudParts.begin(), kHudParts.end(), pc) != kHudParts.end()) hud_part_start(c);
    else if (std::find(kHudReturns.begin(), kHudReturns.end(), pc) != kHudReturns.end()) hud_part_end(c, pc);
    else if (!idle_skip.load(std::memory_order_relaxed))
        return;
    // (each a loop of one block that reads and compares, gone round again while what it waits for hasn't come: only
    // an interrupt changes it, and the next is where skip_loop stops)
    else if (pc == kVblankLoop && c.read8(c.cpu.gpr[13] + 0xFFFF8038u) == static_cast<uint8_t>(c.cpu.gpr[3]))
        c.skip_loop(4); // (lbz r4, -32712(r13); cmpw r4, r3; beq)
    else if (pc == kIdleLoop && c.read8(c.cpu.gpr[13] + 0xFFFF803Bu) == static_cast<uint8_t>(c.cpu.gpr[3]))
        c.skip_loop(4); // (lbz r4, -32709(r13); cmpw r4, r3; beq)
    else if (pc == kWordLoop && c.read32(c.cpu.gpr[13] + 0xFFFF8094u) == 0)
        c.skip_loop(4); // (lwz r3, -32620(r13); cmplwi r3, 0; beq)
    else if (pc == kDecLoop && static_cast<int32_t>(c.read_dec()) < 0)
        c.skip_loop(5); // (mfspr r4, dec; cmpwi r4, 0; blt: the decrementer only counts on down until an interrupt)
}
} // namespace

void spikeout_hook(recomp::Context& c, uint32_t pc, void*) { hook(c, pc); }

namespace {
constexpr int kPortraitSize = 192;

std::vector<uint32_t> render_mikhail_portrait(const RomSet& rom, uint8_t costume, bool santa_hat) {
    Real3d memory(rom.region(RomRegionId::Vrom));
    // Upload the boss's original atlas from the player's CROM into an isolated
    // renderer. The live game's texture and scene state are never written.
    constexpr uint32_t texture_header = (1u << 23) | (1u << 20) | (2u << 17) | (2u << 14);
    std::vector<uint16_t> texels(kTextureUploadTexels);
    for (uint32_t tile = 0; tile < kTextureTileCount; ++tile) {
        read_mikhail_tile(rom, tile, costume, texels);
        memory.upload_texture(texture_header | (tile / 2 * 4) | ((tile % 2 * 4) << 7), texels);
    }

    // ROM model references for the normal face, hair and three moving locks.
    // Offsets are a fixed pose in head space (+X forward, +Z up).
    const Mat4 camera{{-.25f, 0, .968246f, 0, .968246f, 0, .25f, 0,
                       0, 1, 0, 0, .045f, santa_hat ? -.04f : .035f, -.95f, 1}};
    auto model = [&](uint32_t address, float x, float y, float z, bool hat = false) {
        auto offset = Mat4::identity();
        offset.m[12] = x;
        offset.m[13] = y;
        offset.m[14] = z;
        return Real3dSceneBuilder::PreviewModel{address, camera * offset, 0, hat};
    };
    auto upper_body = [&](uint32_t address, float x, float y, float z) {
        const Mat4 offset{{-.0617f, 0, .9981f, 0, -.9981f, 0, -.0617f, 0,
                           0, -1, 0, 0, x, y, z, 1}};
        return Real3dSceneBuilder::PreviewModel{address, camera * offset, 0};
    };
    const std::array models{
        upper_body(0x320AC7, .0886f, -.0482f, -.3660f),
        upper_body(0x320A42, .0508f, -.0483f, -.0870f),
        model(0x31F139, 0, 0, 0, santa_hat),
        model(0x31F447, .09473f, -.04833f, -.00440f),
        model(0x31FD7C, -.10889f, -.02051f, -.01367f),
        model(0x31FCDE, -.04394f, -.12207f, -.04346f),
        model(0x31FC40, .07374f, -.12793f, .04931f),
    };
    Real3dScene::Viewport view;
    view.width = view.height = kPortraitSize;
    view.right = view.top = santa_hat ? .34f : .27f;
    view.left = view.bottom = -view.right;
    view.cota = kPortraitSize / (2 * view.top);
    view.sun = {-.45f, .38f, .81f};
    view.sun_intensity = .65f;
    view.ambient = .45f;
    Real3dRenderer renderer(1);
    renderer.render_preview(memory, view, models);

    std::vector<uint32_t> portrait;
    portrait.reserve(kPortraitSize * kPortraitSize);
    const auto pixels = renderer.image();
    for (int y = 0; y < kPortraitSize; ++y) {
        const auto row = pixels.subspan(static_cast<size_t>(y) * Real3dRenderer::kWidth, kPortraitSize);
        portrait.insert(portrait.end(), row.begin(), row.end());
    }
    return portrait;
}

const std::vector<uint32_t>& mikhail_portrait(recomp::Context& c, uint8_t costume, bool santa_hat = false) {
    auto& portrait = c.mikhail_portraits[santa_hat][costume];
    if (portrait.empty()) portrait = render_mikhail_portrait(c.bus.roms(), costume, santa_hat);
    return portrait;
}

struct FighterConfirmation {
    uint8_t slot = 0;
    bool flash = false;
    uint16_t frame_flight = 0;
    uint16_t fighter_advance = 0;
};

FighterConfirmation fighter_confirmation(recomp::Context& c) {
    const auto select = c.read32(kFighterSelectObject);
    if (select < 0x100000 || select > 0x140000 - 0x70) return {};
    const auto flags = c.read32(select + 0x68);
    if (!(flags & 0x10)) return {};
    const auto flash_frame = c.read16(select + 0x5A);
    // The native portrait draw alternates palettes every four logic ticks
    // while the confirm pose runs, then restores the colour portrait.
    return {c.read8(select + 0x2C),
            flash_frame < 95 && (c.read32(0x1000A8) & 4) != 0,
            c.read16(select + 0x58), c.read16(select + 0x6C)};
}

bool mikhail_preview_active(recomp::Context& c) {
    if (!c.mikhail_enabled || !c.mikhail_cursor || !can_select_mikhail(c)) return false;
    const auto mode = c.read16(0x104008);
    if (mode == 0x0501) return true;
    // The original title remains visible through the animation after
    // the roster commits. Stop replacing its art once the task finishes.
    if (mode != 0x0504 && mode != 0x0505) return false;
    const auto select = c.read32(kFighterSelectObject);
    return select >= 0x100000 && select <= 0x140000 - 0x70 &&
           (c.read32(select + 0x68) & 0x10) != 0;
}

struct FighterOverlay {
    std::span<uint32_t> pixels;
    int width, extend;

    void rect(int x, int y, int w, int h, uint32_t colour) const {
        for (int line = y; line < y + h; ++line) {
            auto row = pixels.subspan(static_cast<size_t>(line * width + x + extend), w);
            std::fill(row.begin(), row.end(), colour);
        }
    }

    void character_name(int x, int y, int w, int h, std::span<const std::string_view> mask,
                        uint32_t ink, uint32_t backdrop) const {
        const int source_w = static_cast<int>(mask[0].size());
        const int source_h = static_cast<int>(mask.size());
        for (int dy = 0; dy < h; ++dy) {
            const int top = dy * source_h / h;
            const int bottom = std::max(top + 1, (dy + 1) * source_h / h);
            for (int dx = 0; dx < w; ++dx) {
                const int left = dx * source_w / w;
                const int right = std::max(left + 1, (dx + 1) * source_w / w);
                int coverage = 0;
                for (int sy = top; sy < bottom; ++sy)
                    for (int sx = left; sx < right; ++sx) {
                        const char digit = mask[sy][sx];
                        coverage += digit <= '9' ? digit - '0' : digit - 'a' + 10;
                    }
                const int max_coverage = 15 * (right - left) * (bottom - top);
                uint32_t pixel = 0xFF000000;
                for (int channel = 0; channel < 24; channel += 8) {
                    const auto fg = (ink >> channel) & 255, bg = (backdrop >> channel) & 255;
                    pixel |= ((fg * coverage + bg * (max_coverage - coverage)) / max_coverage) << channel;
                }
                pixels[static_cast<size_t>((y + dy) * width + extend + x + dx)] = pixel;
            }
        }
    }

    void portrait(int x, int y, int w, int h, std::span<const uint32_t> picture,
                  int source_width, int source_height, int crop = 0, bool negative = false) const {
        const int source_w = source_width - 2 * crop, source_h = source_height - 2 * crop;
        for (int dy = 0; dy < h; ++dy) {
            for (int dx = 0; dx < w; ++dx) {
                const auto p = picture[static_cast<size_t>((crop + dy * source_h / h) * source_width + crop + dx * source_w / w)];
                if (p >> 24) pixels[static_cast<size_t>((y + dy) * width + extend + x + dx)] = (p | 0xFF000000u) ^ (negative ? 0x00FFFFFFu : 0u);
            }
        }
    }
};

} // namespace

std::array<uint32_t, 4> mikhail_hair_atlases(recomp::Context& c) {
    std::array<uint32_t, 4> atlases{};
    if (!c.mikhail_enabled) return atlases;
    for (uint32_t seat = 0; seat < atlases.size(); ++seat) {
        const uint32_t player = kPlayerBase + seat * kPlayerStride;
        if (c.read32(player + kActorProfile) == kMikhailProfile)
            atlases[seat] = c.read32(kFirstFighterAtlas + seat * kFighterAtlasStride); // tile 0 is hair
    }
    return atlases;
}

namespace {
std::optional<NativeCharacterArtSpec> mikhail_native_art(recomp::Context& c, uint32_t seat, bool with_portrait) {
    if (!c.mikhail_enabled || !mikhail_seat(c, seat)) return std::nullopt;
    constexpr std::array<uint32_t, 4> kInkStart{0xFFFFE6E1, 0xFFFFCFC7, 0xFFBEF7FF, 0xFFE0FFD4};
    constexpr std::array<uint32_t, 4> kInkEnd{0xFFFF6464, 0xFFFF4A4A, 0xFF3475FF, 0xFF54C74E};
    const auto costume = mikhail_costume(c, seat);
    std::span<const uint32_t> portrait;
    if (with_portrait) portrait = mikhail_portrait(c, costume);
    NativeCharacterArtSpec art{};
    art.name_mask = std::span{kMikhailNameMask};
    art.name_ink = kInkStart[costume];
    art.name_ink_end = kInkEnd[costume];
    art.arcade_name_mask = std::span{kMikhailArcadeName};
    art.portrait = portrait;
    art.portrait_source_width = art.portrait_source_height = kPortraitSize;
    art.portrait_crop = 32;
    art.portrait_offset_y = -27;
    art.portrait_background = 0xFF000000u;
    art.layout = arcade_gameplay_character_layout();
    return art;
}

// Add a provider here when a new playable fighter has its own identity and
// portrait source. All providers share the TileGen art builder and layout.
constexpr std::array kNativeArtProviders{&mikhail_native_art};
std::vector<TilegenRenderer::NativeArtPatch> native_mikhail_selection_art(recomp::Context& c, bool santa_hats);
bool mikhail_continue_preview(recomp::Context& c) {
    const auto flags = c.read32(kContinueFlags);
    return ((flags & kContinuePicking) && c.mikhail_cursor) ||
           ((flags & kContinueConfirmed) && c.read8(kLocalFighterChoice) == kMikhailChoice);
}
} // namespace

std::vector<TilegenRenderer::NativeArtPatch> native_character_art(recomp::Context& c, bool santa_hats) {
    if (c.mikhail_enabled) {
        auto entry = diy_mikhail_entry_art(c);
        if (!entry.empty()) return entry;
    }
    if ((c.read32(kContinueFlags) & kContinuePicking) || mikhail_continue_preview(c) || mikhail_preview_active(c))
        return native_mikhail_selection_art(c, santa_hats);
    const uint32_t local = c.read32(kLocalPlayer);
    if (!is_player(local) || !(c.read32(0x104018) & 1) || c.read16(0x10400A) != 0x0709) return {};
    const uint32_t local_seat = (local - kPlayerBase) / kPlayerStride;
    std::vector<TilegenRenderer::NativeArtPatch> patches;
    for (const auto provider : kNativeArtProviders)
        if (const auto art = provider(c, local_seat, true)) {
            patches = make_native_character_art(*art);
            break;
        }
    for (uint32_t seat = 0; seat < c.teammate_name_tiles.size(); ++seat) {
        if (seat == local_seat) continue;
        const uint16_t position = c.teammate_name_tiles[seat];
        if (!position) continue;
        const int x = (position & 127) * 4, y = (position >> 7) * 8;
        if (x + 72 > TilegenRenderer::kWidth || y + 15 > TilegenRenderer::kHeight) continue;
        for (const auto provider : kNativeArtProviders)
            if (auto art = provider(c, seat, false)) {
                art->layout.name_x = x;
                art->layout.name_y = y + 1;
                art->layout.name_width = 72;
                art->layout.name_height = 14;
                art->layout.lettering_x = 1;
                art->layout.lettering_y = 3;
                art->layout.lettering_width = 69;
                art->layout.lettering_height = 8;
                auto name = make_native_character_name(*art);
                if (!name.pixels.empty()) patches.push_back(std::move(name));
                break;
            }
    }
    return patches;
}

namespace {
TilegenRenderer::NativeArtPatch selection_patch(std::span<const uint32_t> picture, int x, int y, int w, int h,
                                                 bool under_3d = false) {
    TilegenRenderer::NativeArtPatch patch{x, y, w, h, {}};
    patch.under_3d = under_3d;
    patch.pixels.resize(static_cast<size_t>(w) * h);
    for (int row = 0; row < h; ++row)
        std::copy_n(picture.begin() + static_cast<size_t>(y + row) * TilegenRenderer::kWidth + x, w,
                    patch.pixels.begin() + static_cast<size_t>(row) * w);
    return patch;
}

std::vector<TilegenRenderer::NativeArtPatch> native_character_selection_page(const NativeCharacterArtSpec& art,
                                                                              bool negative) {
    std::vector<uint32_t> pixels(TilegenRenderer::kWidth * TilegenRenderer::kHeight);
    const FighterOverlay draw{pixels, TilegenRenderer::kWidth, 0};
    constexpr uint32_t kPanel = 0xFF16171D;
    // Replace the native cards beneath the gold frame. The clear pixels
    // restore the arcade background, including its top and bottom gradients.
    draw.rect(26, 64, 110, 135, kPanel);
    draw.portrait(28, 68, 106, 108, art.portrait, art.portrait_source_width, art.portrait_source_height, 0, negative);
    draw.character_name(52, 181, 58, 9, art.name_mask, art.name_ink, kPanel);
    draw.character_name(315, 306, 140, 20, art.name_mask, 0xFF151515, 0xFFFFFFFF);
    auto cards = selection_patch(pixels, 24, 64, 240, 272, true);
    auto name = selection_patch(pixels, 288, 296, 192, 40, true);
    cards.background_sample_x = name.background_sample_x = 272;
    cards.preserve_foreground = name.preserve_foreground = true;
    return {std::move(cards), std::move(name)};
}

std::vector<TilegenRenderer::NativeArtPatch> native_mikhail_continue_page(NativeCharacterArtSpec art) {
    constexpr int first_cell_x = 64, cell_stride = 96, cell_y = 152, cell_size = 80;
    constexpr int mikhail_x = first_cell_x + kWhite * cell_stride;
    std::vector<uint32_t> pixels(TilegenRenderer::kWidth * TilegenRenderer::kHeight);
    const FighterOverlay draw{pixels, TilegenRenderer::kWidth, 0};
    // White's tile border and the flashing frame remain in the arcade layer.
    draw.rect(mikhail_x + 1, cell_y + 1, cell_size - 2, cell_size - 2, 0xFF000000);
    draw.portrait(mikhail_x + 1, cell_y + 1, cell_size - 2, cell_size - 2,
                  art.portrait, art.portrait_source_width, art.portrait_source_height, 0);
    std::vector<TilegenRenderer::NativeArtPatch> patches;
    for (const int slot : {0, 2, 3})
        patches.push_back(selection_patch(pixels, first_cell_x + slot * cell_stride, cell_y, cell_size, cell_size));
    patches.push_back(selection_patch(pixels, mikhail_x + 1, cell_y + 1, cell_size - 2, cell_size - 2));
    art.arcade_name_mask = std::span{kMikhailArcadeName};
    art.name_ink_end = 0xFFFF6464;
    art.layout = arcade_gameplay_character_layout();
    art.layout.name_x = mikhail_x + 9;
    art.layout.name_y = cell_y + cell_size + 6;
    patches.push_back(make_native_character_name(art));
    return patches;
}

std::vector<TilegenRenderer::NativeArtPatch> native_mikhail_selection_art(recomp::Context& c, bool santa_hats) {
    if (!c.mikhail_enabled || !can_select_mikhail(c)) return {};
    const bool selecting = mikhail_preview_active(c);
    const bool continuing = !selecting && mikhail_continue_preview(c);
    if (!selecting && !continuing) return {};
    (void)santa_hats; // Static artwork matches the original four fighter photos in every season.
    NativeCharacterArtSpec art{};
    art.name_mask = std::span{kMikhailNameMask};
    art.name_ink = 0xFFE8E8EC;
    art.portrait = kMikhailSelectionPortrait;
    art.portrait_source_width = art.portrait_source_height = kMikhailSelectionPortraitSize;
    if (continuing) return native_mikhail_continue_page(art);
    return native_character_selection_page(art, fighter_confirmation(c).flash);
}
} // namespace

struct SelectionIdle {
    std::shared_ptr<const Real3d> memory;
    std::vector<std::array<Real3dScene, 2>> frames, approach;
    std::atomic<bool> ready{false};
    std::jthread worker;
};

static void prepare_selection_idle(recomp::Context& cabinet) {
    if (cabinet.selection_idle || !cabinet.mikhail_enabled) return;
    auto cache = std::make_shared<SelectionIdle>();
    cabinet.selection_idle = cache;
    const auto functions = cabinet.functions();
    const auto blocks = cabinet.blocks_table();
    // Run one silent local cabinet with the same guest code and ROM. Its
    // inputs, memory and clock are independent of the visible cabinet.
    cache->worker = std::jthread(
        [result = cache.get(), roms = &cabinet.bus.roms(),
         functions = std::vector(functions.begin(), functions.end()),
         blocks = std::vector(blocks.begin(), blocks.end())](std::stop_token stop) {
        struct Finished {};
        try {
            auto bus = std::make_shared<Bus>(*roms);
            bus->set_security_key(kSpikeoutFinalEdition.security_key);
            recomp::Context actor(*bus, functions);
            actor.set_blocks(blocks);
            install_spikeout_hooks(actor);
            actor.mikhail_enabled = true;
            recomp::FrameTiming timing;
            actor.set_scheduler(&timing);
            actor.limit_cycles(timing.frame_cycles() * 3620);
            Real3dSceneBuilder gather;
            Real3dScene game_scene;
            uint16_t previous_pose = 0;
            bool walking = false;
            timing.on_frame_end = [&] {
                if (stop.stop_requested()) throw Finished{};
                const auto frame = timing.frames();
                bus->midi_out().clear();
                bus->inputs.controls2 = 0xFF ^ kMikhailAccountControl;
                bus->inputs.bank0 = frame >= 1200 && frame < 1206 ? 0xFE :
                                    frame >= 1300 && frame < 1306 ? 0xEF : 0xFF;
                bus->inputs.controls = frame >= 1632 && frame < 1634 ? 0xDF :
                                       frame >= 1660 && frame < 1662 ? 0xFE :
                                       walking ? 0xDF : 0xFF;
                // Skip the stage entrance. Wait for a full armed idle cycle.
                if (frame < 3030) return;
                const uint32_t player = actor.read32(kLocalPlayer);
                if (!is_player(player) || actor.read32(player + kActorProfile) != kMikhailProfile ||
                    (!sword_object(actor, actor.read16(player + kHeldItems)) &&
                     !sword_object(actor, actor.read16(player + kHeldItems + 2)))) return;
                const auto pose = actor.read16(player + kAction + 2);
                if (walking) {
                    if (!(actor.read32(player + kActionFlags) & kWalkFlag)) return;
                } else {
                    if (actor.read16(player + kAction) != kIdle) return;
                    if (result->frames.empty() && pose != 1) return;
                    if (!result->frames.empty() && pose != previous_pose + 1) {
                        if (pose == 1 && result->frames.size() == 64) {
                            result->memory = std::shared_ptr<const Real3d>(bus, &bus->real3d());
                            walking = true;
                            return;
                        }
                        result->frames.clear();
                        if (pose != 1) return;
                    }
                }
                gather.build(bus->real3d(), game_scene);
                std::array<Real3dScene, 2> packet;
                if (!gather.build_fighter_idle(bus->real3d(), packet[0], false) ||
                    !gather.build_fighter_idle(bus->real3d(), packet[1], true)) return;
                if (walking) {
                    result->approach.push_back(std::move(packet));
                    if (result->approach.size() == 128) throw Finished{};
                } else {
                    result->frames.push_back(std::move(packet));
                    previous_pose = pose;
                }
            };
            actor.run(actor.cpu.pc, false);
        } catch (const Finished&) {
        } catch (const std::exception&) {
            // This is cosmetic. The selection screen remains usable if preparation fails.
        }
        if (!result->memory) result->frames.clear();
        result->ready.store(true, std::memory_order_release);
    });
}

std::shared_ptr<const Real3d> mikhail_selection_scene(recomp::Context& c, Real3dSceneBuilder& builder,
                                                       Real3dScene& scene, uint64_t frame, bool santa_hats) {
    prepare_selection_idle(c);
    if (!mikhail_preview_active(c)) {
        c.mikhail_page_first_frame = UINT64_MAX;
        return {};
    }
    if (c.mikhail_page_first_frame == UINT64_MAX || frame < c.mikhail_page_first_frame)
        c.mikhail_page_first_frame = frame;
    const auto confirmation = fighter_confirmation(c);
    const auto& idle = *c.selection_idle;
    auto memory = idle.ready.load(std::memory_order_acquire) ? idle.memory : nullptr;
    if (!memory) {
        // Use the live texture memory while the preview prepares.
        memory = std::shared_ptr<const Real3d>(std::shared_ptr<const Real3d>{}, &c.bus.real3d());
    }
    // The arcade cursor is itself a 3D model (viewport 2), not part of the
    // portrait layer. Keep the native scene and its moving frame; replace
    // only the right-hand fighter's viewport (4).
    builder.build(c.bus.real3d(), scene);
    // Slide the arcade's own animated gold frame from its last native cell to
    // the first cell on this page. Move its existing 3D vertices, preserving
    // the game's border artwork and its per-frame movement.
    for (const auto& model : scene.models) {
        if (model.address != 0x4B2785 || model.viewport >= scene.viewports.size()) continue;
        const auto& vp = scene.viewports[model.viewport];
        float min_x = 10000, min_y = 10000;
        for (uint32_t i = model.first_polygon; i < model.first_polygon + model.polygon_count; ++i) {
            const auto& poly = scene.polygons[i];
            for (uint32_t j = 0; j < poly.vertex_count; ++j) {
                const auto& v = scene.vertices[poly.first_vertex + j];
                if (v.z >= -.001f) continue;
                min_x = std::min(min_x, vp.x + (v.x / -v.z - vp.left) * vp.width / (vp.right - vp.left));
                min_y = std::min(min_y, vp.y + (vp.top - v.y / -v.z) * vp.height / (vp.top - vp.bottom));
            }
        }
        if (min_x > 1000 || min_y > 1000) break;
        const float progress = std::clamp(static_cast<float>(frame - c.mikhail_page_first_frame) / 8.f, 0.f, 1.f);
        // Once the frame flies away, offset from its original cell without
        // pinning its animated bounds back to the portrait.
        const float dx = confirmation.frame_flight
            ? (confirmation.slot == 1 || confirmation.slot == 2 ? -120.f : 0.f)
            : (18.f - min_x) * progress;
        const float dy = confirmation.frame_flight
            ? (confirmation.slot == 1 || confirmation.slot == 3 ? -136.f : 0.f)
            : (58.f - min_y) * progress;
        for (uint32_t i = model.first_polygon; i < model.first_polygon + model.polygon_count; ++i) {
            const auto& poly = scene.polygons[i];
            for (uint32_t j = 0; j < poly.vertex_count; ++j) {
                auto& v = scene.vertices[poly.first_vertex + j];
                v.x += dx * (-v.z) * (vp.right - vp.left) / vp.width;
                v.y -= dy * (-v.z) * (vp.top - vp.bottom) / vp.height;
            }
        }
        break;
    }

    constexpr uint16_t kNativeFighterViewport = 4;
    std::erase_if(scene.polygons, [](const auto& p) { return p.viewport == kNativeFighterViewport; });
    // This scene combines independent frames and has no model interpolation metadata.
    scene.models.clear();
    if (memory.get() == &c.bus.real3d()) return memory;
    const bool advancing = confirmation.fighter_advance != 0;
    const auto& replacement = advancing && !idle.approach.empty()
        ? idle.approach[std::min<size_t>(confirmation.fighter_advance - 1, idle.approach.size() - 1)][santa_hats]
        : idle.frames[(frame - c.mikhail_page_first_frame) % idle.frames.size()][santa_hats];
    const auto viewport = static_cast<uint16_t>(scene.viewports.size());
    auto view = replacement.viewports.front();
    if (kNativeFighterViewport < scene.viewports.size())
        view.priority = scene.viewports[kNativeFighterViewport].priority;
    const float step_x = (view.right - view.left) / view.width;
    const float step_y = (view.top - view.bottom) / view.height;
    const float advance = std::clamp((confirmation.fighter_advance - 1.f) / 128.f, 0.f, 1.f);
    if (advancing) {
        // Open the preview viewport to the full selection screen as the
        // player approaches. At the start it projects to the same position.
        view.left -= view.x * step_x;
        view.top += view.y * step_y;
        view.x = view.y = 0;
        view.width = TilegenRenderer::kWidth;
        view.height = TilegenRenderer::kHeight;
        view.right = view.left + view.width * step_x;
        view.bottom = view.top - view.height * step_y;
    }
    scene.viewports.push_back(view);
    const auto first_vertex = static_cast<uint32_t>(scene.vertices.size());
    scene.vertices.insert(scene.vertices.end(), replacement.vertices.begin(), replacement.vertices.end());
    if (advancing) {
        const float depth = 5.2f * advance * advance;
        for (auto& vertex : std::span(scene.vertices).subspan(first_vertex)) {
            vertex.z += depth;
            vertex.x -= 139.f * step_x * advance * std::max(0.f, -vertex.z);
        }
    }
    for (auto polygon : replacement.polygons) {
        polygon.viewport = viewport;
        polygon.first_vertex += first_vertex;
        scene.polygons.push_back(polygon);
    }
    std::stable_sort(scene.polygons.begin(), scene.polygons.end(),
                     [](const auto& a, const auto& b) { return a.priority < b.priority; });
    scene.stats.viewports = static_cast<uint32_t>(scene.viewports.size());
    scene.stats.polygons = static_cast<uint32_t>(scene.polygons.size());
    return memory;
}

bool render_mikhail_selection(recomp::Context& c, Real3dRenderer& renderer, uint64_t frame, bool santa_hats) {
    prepare_selection_idle(c);
    if (!mikhail_preview_active(c)) {
        c.mikhail_page_first_frame = UINT64_MAX;
        return false;
    }
    Real3dSceneBuilder builder;
    Real3dScene scene;
    const auto memory = mikhail_selection_scene(c, builder, scene, frame, santa_hats);
    renderer.render(*memory, scene);
    return true;
}

void set_idle_skip(bool on) { idle_skip.store(on, std::memory_order_relaxed); }

void install_spikeout_hooks(recomp::Context& c) { c.set_hook(spikeout_hook, nullptr); }

} // namespace m3::games
