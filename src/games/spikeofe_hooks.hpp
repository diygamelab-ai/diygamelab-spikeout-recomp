// Spikeout's hooks (m3::GameSpec::hooks): observers in the recompiled game
// code for widescreen's sides (m3::TileSides). They only read the game's
// registers and memory.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace recomp {
class Context;
}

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
struct MikhailVisuals {
    std::string name = "MIKHAIL";
    // 192 x 192 ARGB pixels. Empty: the boss's original 3D portrait.
    std::vector<uint32_t> portrait;
};
void set_mikhail_visuals(std::shared_ptr<const MikhailVisuals> visuals);
void paint_mikhail_labels(recomp::Context& c, std::span<uint32_t> pixels, int width, int extend = 0, int hud_shift = 0,
                          bool santa_hats = false);
// The game's waits (the vblank wait's loop 0x36E08, the main loop's 0x36EF8, 0x36F24 and 0x36F44: each reading until
// an interrupt changes what it waits for) gone round at once up to the next thing due, rather than spun
// (recomp::Context::skip_loop: the same state, its time not spent). On unless turned off (gamerun and spikeout
// --no-idle-skip, SPIKEOUT_NO_IDLE_SKIP=1); every board of a process alike.
void set_idle_skip(bool on);

// The radar (m3::Real3dSceneBuilder::set_hud_viewport): the first viewport (culling RAM 0x800000) at priority 3,
// over the whole screen (G and S its marks); at priority 0 the same viewport is the game's main scene (cut scenes).
constexpr uint32_t kRadarViewport = 0x800000;
constexpr int kRadarPriority = 3;

} // namespace m3::games
