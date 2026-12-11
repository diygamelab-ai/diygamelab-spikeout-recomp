// Spikeout's hooks (m3::GameSpec::hooks): observers in the recompiled game
// code for widescreen's sides (m3::TileSides). They only read the game's
// registers and memory.
#pragma once

#include <cstdint>

namespace recomp {
class Context;
}

namespace m3::games {

inline constexpr uint32_t kSpikeoutDamageStore = 0x227B8;

// Calls the hooks at the blocks kHooks names (games/spikeofe.cpp).
void install_spikeout_hooks(recomp::Context& c);
// The hooks themselves, for a tool's own hook to pass the others on to.
void spikeout_hook(recomp::Context& c, uint32_t pc, void* user);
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
