// Spikeout's hooks (m3::GameSpec::hooks): observers in the recompiled game
// code for widescreen's sides (m3::TileSides). They only read the game's
// registers and memory.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include "runtime/real3d_scene.hpp"
#include "runtime/tilegen.hpp"

namespace recomp {
class Context;
}
namespace m3 { class Real3dRenderer; }

namespace m3::games {

// Active-low bit on the second controls port, carried in the arcade link's input word.
inline constexpr uint8_t kSwordControl = 1;
// Active-low, per-cabinet entitlement carried in the same recorded input byte.
inline constexpr uint8_t kMikhailAccountControl = 0x80;

// Native link screens translate their fighter IDs through four-entry picture tables.
inline constexpr uint32_t kLinkGroupCopyChoice = 0x12980;
inline constexpr uint32_t kLoadArcadePicture = 0x092EC;
inline constexpr uint32_t kDrawArcadePicture = 0x0948C;
inline constexpr uint32_t kDrawArcadePictureAt = 0x06C24;

inline constexpr uint32_t kSpikeoutDamageStore = 0x227B8;

// Calls the hooks at the blocks kHooks names (games/spikeofe.cpp).
void install_spikeout_hooks(recomp::Context& c);
// The hooks themselves, for a tool's own hook to pass the others on to.
void spikeout_hook(recomp::Context& c, uint32_t pc, void* user);
// Texture upload headers for the hair of each playable Mikhail, indexed by seat. Zero means no Mikhail.
std::array<uint32_t, 4> mikhail_hair_atlases(recomp::Context& c);
// DIY overlay observer. The native call draws the bar even when the character name blinks.
inline constexpr uint32_t kObserveTeammateBar = 0x1AD10;
std::vector<TilegenRenderer::NativeArtPatch> native_character_art(recomp::Context& c, bool santa_hats = false);
// Replaces the native White selection model with Mikhail's ROM 3D geometry.
// The texture memory is immutable and may also be read by the window's GPU thread.
std::shared_ptr<const Real3d> mikhail_selection_scene(recomp::Context& c, Real3dSceneBuilder& builder,
                                                       Real3dScene& scene, uint64_t frame, bool santa_hats = false);
bool render_mikhail_selection(recomp::Context& c, Real3dRenderer& renderer, uint64_t frame, bool santa_hats = false);
// The game's waits (the vblank wait's loop 0x36E08, the main loop's 0x36EF8, 0x36F24 and 0x36F44: each reading until
// an interrupt changes what it waits for) gone round at once up to the next thing due, rather than spun
// (recomp::Context::skip_loop: the same state, its time not spent). On unless turned off (gamerun and spikeout
// --no-idle-skip, SPIKEOUT_NO_IDLE_SKIP=1); every board of a process alike.
void set_idle_skip(bool on);

// The yellow frame is drawn only when the in-game map is open.
inline constexpr int kNativeMapLeft = 343;
inline bool native_map_open(const TilegenRenderer& tilegen) {
    const auto top = tilegen.top();
    const auto border_colour = [](uint32_t p) {
        return ((p >> 16) & 255u) > 160 && ((p >> 8) & 255u) > 80 && (p & 255u) < 80;
    };
    return border_colour(top[230 * TilegenRenderer::kWidth + kNativeMapLeft]) &&
           border_colour(top[377 * TilegenRenderer::kWidth + 400]);
}

// The radar (m3::Real3dSceneBuilder::set_hud_viewport): the first viewport (culling RAM 0x800000) at priority 3,
// over the whole screen (G and S its marks); at priority 0 the same viewport is the game's main scene (cut scenes).
constexpr uint32_t kRadarViewport = 0x800000;
constexpr int kRadarPriority = 3;

} // namespace m3::games
