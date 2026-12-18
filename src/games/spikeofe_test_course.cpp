#include "games/spikeofe_test_course.hpp"

#include "recomp/context.hpp"
#include "runtime/bus.hpp"
#include "runtime/tilegen.hpp"
#include "test_course_data.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <span>
#include <utility>

namespace m3::games {
namespace {

constexpr uint32_t kAreaEntry = 0x59C7C;
constexpr uint32_t kWallContact = 0x51008;
constexpr uint32_t kRequestedArea = 0x104013;
constexpr uint32_t kLinkAdmission = 0x4B494;
constexpr uint32_t kLinkAcceptEntry = 0x5B248;
constexpr uint32_t kLinkContinuePackets = 0x5B5C8;
constexpr uint32_t kLinkFighterTimer = 0x5B5FC;
constexpr uint32_t kLinkPrepareContinue = 0x5B95C;
constexpr uint32_t kLinkRestoreContinue = 0x5BB44;
constexpr uint32_t kRestoreLinkedActors = 0x5A224;
constexpr uint32_t kReceivedAreaState = 0x365000;
constexpr uint32_t kReceivedScript = kReceivedAreaState + 0x08;
constexpr uint32_t kReceivedStage = kReceivedAreaState + 0x3A;
constexpr uint32_t kReceivedArea = kReceivedAreaState + 0x44;
constexpr uint32_t kAreaTable = 0xA1D24;
constexpr uint32_t kAreaScript = 0x11BA90;
constexpr uint32_t kAreaTimerFlags = 0x11BAD4;
constexpr uint32_t kAreaElapsed = 0x11BD22;
constexpr uint32_t kAreaPhase = 0x11BD24;
constexpr uint32_t kPlayerTime = 0x1062B0;
constexpr uint32_t kAreaId = 0x10402D;
constexpr uint32_t kGameMode = 0x10400A;
constexpr uint32_t kContinueFlags = 0x106004, kContinueConfirmed = 0x100;
constexpr uint32_t kCabinetRecords = 0x140018, kCabinetAdmission = 0x200;
constexpr uint32_t kContinueRequest = 2;
constexpr uint32_t kFighterBase = 0x1A0000, kFighterStride = 0x4000;
constexpr uint32_t kFighterLive = 1, kFighterAwaitingRestore = 0x4000;
constexpr uint32_t kStageId = 0x10402C;
constexpr uint32_t kStageFlags = 0x1062A0;
constexpr uint32_t kTerrainMode = 0x47000B;
constexpr uint32_t kGrid = 0x106168;
constexpr uint32_t kObjectTable = 0x10411C;
constexpr uint32_t kCameraTask = 0x104150;
constexpr uint32_t kStageTask = 0x104108;
constexpr uint32_t kEnemyProfileOffset = 0x14;
constexpr uint32_t kCameraGateTarget = 0xAD4;
constexpr uint32_t kCourseSetup = 0x5A7D00;
constexpr uint32_t kSceneryScript = 0x5A7E00, kSavedAreaScript = 0x5A7E20;
constexpr uint32_t kRoadRouteScript = 0x5A7E80, kRouteScript = 0x5A7F00;
constexpr uint32_t kProgress = 0x5A7F40, kProgressMagic = 0x54435253; // TCRS
constexpr uint32_t kRoadTextureRecord = 0xD4730, kRoadObjectRecord = 0xD473C;
constexpr uint32_t kRoadDoorRecords = 0xD446C;
constexpr uint32_t kRoadDoorRecordBytes = 8 * 8;
constexpr uint32_t kRoadDoorsRestored = kProgress + 32;
constexpr uint32_t kCourseDataMarker = kProgress + 36;
constexpr uint32_t kLegacyCourseData = 0x54435243; // TCRC, short corridor
constexpr uint32_t kSingleTerraceData = 0x54435244; // TCRD, long corridor
constexpr uint32_t kMirroredTerraceData = 0x54435245; // TCRE, mirrored terraces
constexpr uint32_t kOffsetTreeData = 0x54435246; // TCRF, tree behind the house
constexpr uint32_t kCourseDataMagic = 0x54435247; // TCRG, tree alongside the house
constexpr uint32_t kLegacyCorridorGrid = 0x5A0000;
constexpr TestCourseLayout kLegacyCorridor{-2, 30, 28, 60, -1.15f, 11, 15, {25, 36, 6, 3}, {}};
constexpr TestCourseLayout kSingleTerraceCorridor{-2, 30, 28, 90, -1.15f, 11, 15, {25, 36, 6, 3}, {85, 57.5f}};
constexpr TestCourseLayout kPriorMirroredCorridor{
    -2, 30, 28, 90, -1.15f, 11, 15, {25, 36, 6, 3}, {71, 57.5f}, true};
constexpr TestCourseLayout kOffsetTreeCorridor{
    -2, 30, 28, 90, -1.15f, 11, 15, {25, 36, 6, 3}, {62.5f, 57.5f, 4.5f}, true};
constexpr uint32_t kScheduledExit = kProgress + 40;
constexpr uint32_t kSideGateState = kProgress + 44;
constexpr uint32_t kSideGateFrame = kProgress + 48;
constexpr uint32_t kBossDataMarker = kProgress + 52;
// The original Area loader can leave scenery data here. Only a tagged
// state written by the course may arm a side-gate transition.
enum class SideGateState : uint32_t {
    idle = 0,
    hit = 0x53474448,        // SGDH
    scheduled = 0x53474453,  // SGDS
    entering = 0x53474445,   // SGDE
    used = 0x53474455,       // SGDU
};
constexpr uint32_t kPhoenixBossData = 0x50484F58; // PHOX
constexpr uint32_t kLegacyBossScript = 0x5A6818;
constexpr uint32_t kRoadGrid = 0x480000;
constexpr uint32_t kFenceBaseOffset = 0x2C;
// The continuous rear railing, from the junction on the left to the right end.
// Each panel has an upper collision surface and a base.
constexpr std::array<uint32_t, 11> kRearFencePanels{
    0x481A70, 0x481C80, 0x481C28, 0x481B20, 0x4819C0, 0x481910,
    0x481A18, 0x481AC8, 0x481B78, 0x481968, 0x481CD8,
};
constexpr uint32_t kRoadResumeRecord = 0x02350456;
constexpr uint32_t kRoadEncounterRecords = 0xD4960;
constexpr uint32_t kRoadCameraHandoff = 0xD5274;
constexpr uint32_t kRoadEnemyProfileRecord = 0xD5318;
constexpr uint32_t kDocksEnemyProfileRecord = 0xD5BF0;
constexpr uint32_t kRoadFogRecord = 0xD49BC;
constexpr uint8_t kStart = 75, kCorridor = 22, kBoss = 17, kResults = 36, kResume = 86;
constexpr uint8_t kGateObject = 13;
constexpr uint32_t kFirstReceivedCabinet = 0x140400, kCabinetPacketStride = 0x300;
constexpr uint32_t kOutgoingCabinet = 0x140100, kLinkGateState = 0x57;
constexpr uint32_t kLinkExitFrame = 0x58, kExitLeadFrames = 12;
constexpr uint8_t kLinkGateReady = 0xA7, kLinkGateHit = 0xA8, kLinkSideGateUsed = 0xA9;
constexpr uint32_t kGateHit = 0x08000000, kGateBroken = 0x04000000;
constexpr uint32_t kGatePhase = 0x02, kPauseAreaTimer = 0x80000000;
constexpr uint16_t kGateTime = 0x07BF;
constexpr int kPhotoStillFrames = 29, kPhotoBlendFrames = 32;
constexpr float kTurn = 2 * std::numbers::pi_v<float>;

// The native view is a rigid transform. Its inverse takes eye space back
// to the world, so the renderer can apply a new view to native models.
Mat4 inverse_view(const Mat4& view) {
    Mat4 inverse = Mat4::identity();
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            inverse.m[col * 4 + row] = view.m[row * 4 + col];
            inverse.m[12 + row] -= inverse.m[col * 4 + row] * view.m[12 + col];
        }
    }
    return inverse;
}

void copy_to_ram(Bus& bus, uint32_t address, std::span<const uint8_t> bytes) {
    for (uint8_t byte : bytes) bus.write8(address++, byte);
}

void copy_native_record(Bus& bus, uint32_t destination, uint32_t source, uint32_t size) {
    for (uint32_t offset = 0; offset < size; offset += 4)
        bus.write32(destination + offset, bus.read32(source + offset));
}

uint32_t entry(uint8_t id) { return kAreaTable + 8 * id; }

void install_enemy_profile(Bus& bus, bool phoenix = false) {
    const uint32_t task = bus.read32(kStageTask);
    const uint32_t profile = bus.read32((phoenix ? kDocksEnemyProfileRecord : kRoadEnemyProfileRecord) + 4);
    if (task && profile && bus.read32(task + kEnemyProfileOffset) != profile)
        bus.write32(task + kEnemyProfileOffset, profile);
}

uint32_t gate_object(Bus& bus) {
    const uint32_t table = bus.read32(kObjectTable);
    return table != 0 && table < 0x800000 - 24322 ? table + 2028 + 24 * kGateObject : 0;
}

struct LinkedGate {
    bool ready = false;
    uint32_t exit_frame = 0;
    bool side_gate_used = false;
};

LinkedGate linked_gate(Bus& bus, uint8_t area) {
    LinkedGate gate;
    for (uint32_t packet = kFirstReceivedCabinet; packet <= 0x140D00; packet += kCabinetPacketStride) {
        if (bus.read8(packet + 0x3E) != 7 || bus.read8(packet + 0x3F) != area) continue;
        const uint8_t signal = bus.read8(packet + kLinkGateState);
        if (signal == kLinkGateReady || signal == kLinkGateHit) gate.ready = true;
        if (signal == kLinkSideGateUsed) gate.side_gate_used = true;
        if (signal == kLinkGateHit) {
            const uint32_t frame = bus.read32(packet + kLinkExitFrame);
            if (!gate.exit_frame || (frame && frame < gate.exit_frame)) gate.exit_frame = frame;
        }
    }
    return gate;
}

bool on_road(Bus& bus) {
    return bus.read8(kGameMode) == 7 && bus.read8(kStageId) == 7 &&
        bus.read8(kAreaId) == kResume && bus.read32(kGrid) == kRoadGrid;
}

SideGateState side_gate_state(Bus& bus) {
    return static_cast<SideGateState>(bus.read32(kSideGateState));
}

void set_side_gate_state(Bus& bus, SideGateState state) {
    bus.write32(kSideGateState, static_cast<uint32_t>(state));
}

void restore_road_doors(Bus& bus) {
    const uint32_t table = bus.read32(kObjectTable);
    if (!table || table >= 0x800000 - 24322) return;
    // Stage 1's opening script enables the automatic doors before the road.
    // Action 03/07 sets the door update flag. Let the native routines still
    // animate the doors and update their collision when a fighter approaches.
    for (uint32_t record = kRoadDoorRecords; record < kRoadDoorRecords + kRoadDoorRecordBytes; record += 8) {
        const uint32_t object = table + 2028 + 24 * bus.read8(record + 7);
        bus.write32(object, bus.read32(object) | 0x00400000u);
    }
    bus.write8(kRoadDoorsRestored, 1);
}

void restore_stage_one_scenery(Bus& bus) {
    // The native first Area's setup enables landscape and sky. The coastal
    // road's setup assumes that the first Area has already enabled them.
    bus.write8(kTerrainMode, 0);
    bus.write32(kStageFlags, bus.read32(kStageFlags) | 0x20u);

    // The original route has already blended to the road's fog preset.
    // Read its native blend command and resume at the end of that blend.
    const uint32_t camera = bus.read32(kCameraTask);
    const uint16_t duration = bus.read16(kRoadFogRecord + 4);
    bus.write8(camera + 0xB80, bus.read8(kRoadFogRecord + 3));
    bus.write16(camera + 0xB84, duration);
    bus.write16(camera + 0xB86, duration);
    bus.write32(camera, bus.read32(camera) | 0x400u);
    restore_road_doors(bus);
}

uint32_t add_road_scenery(Bus& bus, uint32_t script) {
    // The skipped Area preloads the road materials and installs this object list.
    // Variant 4 fills the road's base tiles before the native road switches to 5.
    bus.write32(script, bus.read32(kRoadTextureRecord));
    bus.write32(script + 4, 0x04000000);
    copy_native_record(bus, script + 8, kRoadObjectRecord, 12);
    return script + 20;
}

} // namespace

uint64_t TestCourse::network_tag() {
    // Bump the rules revision when the course changes the guest simulation.
    constexpr uint64_t rules_revision = 17;
    uint64_t hash = 0xCBF29CE484222325ull ^ rules_revision;
    for (uint8_t byte : test_course_data::corridor_data)
        hash = (hash ^ byte) * 0x100000001B3ull;
    for (uint8_t byte : test_course_data::boss_data)
        hash = (hash ^ byte) * 0x100000001B3ull;
    return hash;
}

void TestCourse::install(recomp::Context& context, bool report, bool linked) {
    enabled_ = true;
    report_ = report;
    linked_ = linked;
    context.observe_hook(kAreaEntry, [](recomp::Context& c, uint32_t, void* user) {
        static_cast<TestCourse*>(user)->enter(c);
    }, this);
    context.observe_hook(kWallContact, [](recomp::Context& c, uint32_t, void* user) {
        static_cast<TestCourse*>(user)->check_side_gate_hit(c);
    }, this);
    if (linked_) {
        context.observe_hook(kRestoreLinkedActors, [](recomp::Context& c, uint32_t, void* user) {
            const auto& course = *static_cast<const TestCourse*>(user);
            const auto area = c.bus.read8(kReceivedArea);
            const auto script = c.bus.read32(kReceivedScript);
            if (c.bus.read8(kReceivedStage) != 7) return;
            // The arcade restores live actors from the received state before
            // it applies the Area script and the local Area number.
            if (area == course.area_id(kBoss) && script == test_course_data::boss_script)
                install_enemy_profile(c.bus, true);
            else if (area == course.area_id(kCorridor) && script == test_course_data::corridor_script)
                install_enemy_profile(c.bus);
        }, this);
    }
    const auto allow_course_entry = [](recomp::Context& c, uint32_t pc, void* user) {
        auto& course = *static_cast<TestCourse*>(user);
        // A host-state load or rollback restores RAM before this object's
        // next frame_end. Rebuild its cache before any admission decision.
        course.read_progress(c.bus);
        if (!course.section_ || course.leaving_ ||
            c.bus.read8(kAreaId) != course.area_id(course.section_)) return;

        // Linked entry while the encounter is running predates the Continue
        // exception. Keep it for players joining a Network Play room in progress.
        const bool allow_linked_entry = course.linked_ && !course.gate_ready_;
        if (!allow_linked_entry) {
            if (pc == kLinkAdmission) return;
            bool continuing = (c.bus.read32(kContinueFlags) & kContinueConfirmed) != 0;
            // The continuing player's own selection flags are private to that
            // cabinet. Other cabinets see its Continue request in the native ring.
            if (course.linked_ && !continuing) {
                for (uint32_t seat = 0; seat < 4; ++seat) {
                    const uint32_t record = c.bus.read32(kCabinetRecords + seat * 4);
                    if (record >= 0x140100 && record < 0x145000 &&
                        (c.bus.read32(record + kCabinetAdmission) & kContinueRequest)) {
                        continuing = true;
                        break;
                    }
                }
            }
            if (pc == kLinkRestoreContinue && !continuing) {
                // The selection overlay can finish before the Area task gives
                // the newly spawned actor its controls back. The native task
                // clears this actor bit when it restores the fighter.
                for (uint32_t seat = 0; seat < 4; ++seat) {
                    const uint32_t actor = kFighterBase + seat * kFighterStride;
                    if ((c.bus.read32(actor) & (kFighterLive | kFighterAwaitingRestore)) ==
                            (kFighterLive | kFighterAwaitingRestore) && c.bus.read16(actor + 0x3F02)) {
                        continuing = true;
                        break;
                    }
                }
            }
            if (!continuing || !(c.bus.read32(kAreaTimerFlags) & kPauseAreaTimer)) return;
        }
        // Only change the native tests' operands. The area clock and original
        // map's position checks must keep seeing the actual pause bit in RAM.
        if (pc == kLinkFighterTimer)
            c.cpu.gpr[7] |= 0x04000000u;
        else
            c.cpu.gpr[pc == kLinkAcceptEntry ? 3 : 4] &= ~kPauseAreaTimer;
    };
    for (const uint32_t pc : {kLinkAdmission, kLinkAcceptEntry, kLinkContinuePackets, kLinkFighterTimer,
                              kLinkPrepareContinue, kLinkRestoreContinue})
        context.observe_hook(pc, allow_course_entry, this);
}

const TestCourseLayout* TestCourse::layout() const {
    if (section_ == kCorridor) {
        return saved_corridor_layout_ ? saved_corridor_layout_ : &test_course_data::corridor_layout;
    }
    if (section_ == kBoss) return &test_course_data::boss_layout;
    return nullptr;
}

uint8_t TestCourse::area_id(uint8_t section) const {
    // Initial joins use the native opening Area number. The boss room keeps
    // its course ID because the arcade reserves Area 85 for a linked cutscene.
    if (linked_ && section == kCorridor) return kStart;
    return section;
}

void TestCourse::update_photo_camera(Bus& bus, uint64_t frame, std::size_t player) {
    if (section_ != kCorridor || leaving_ || bus.read16(kGameMode) != 0x0709 ||
        bus.read8(kAreaId) != area_id(kCorridor) || player >= 4) {
        photo_ = {};
        return;
    }
    // Each cabinet's own player has a fixed character slot in guest RAM.
    const uint32_t actor = 0x1A0000 + static_cast<uint32_t>(player) * 0x4000;
    if (!bus.read8(actor) || !bus.read16(actor + 0x3F02)) {
        photo_ = {};
        return;
    }
    if (frame != photo_.frame + 1) photo_ = {};
    const std::array position{std::bit_cast<float>(bus.read32(actor + 0x10)),
                              std::bit_cast<float>(bus.read32(actor + 0x14)),
                              std::bit_cast<float>(bus.read32(actor + 0x18))};
    const uint16_t heading = bus.read16(actor + 0x2A);
    const float facing = heading * (kTurn / 65536.0f);
    const auto& room = *layout();
    const auto& platform = room.platform;
    const auto trees = room.decor.trees(room.left, room.near, room.right, room.far);
    const auto gap = [&](const auto& tree) { return std::hypot(position[0] - tree.x, position[2] - tree.z); };
    const float reflected_x = room.left + room.right - position[0];
    const bool left_platform = room.mirror_platform && reflected_x >= platform.left && reflected_x <= room.right;
    const bool on_platform = platform.rise > 0 &&
        (left_platform || (position[0] >= platform.left && position[0] <= room.right)) &&
        position[2] >= room.near && position[2] <= platform.far &&
        std::abs(position[1] - (room.floor + platform.rise)) < 0.35f;
    const auto& floor_tree = !room.mirror_platform && gap(trees[1]) < gap(trees[0]) ? trees[1] : trees[0];
    const Real3dSceneBuilder::TestRoom::Tree house{(room.left + room.right) * 0.5f, room.decor.house_z, 1.0f};
    const bool by_house = room.decor.house_z != 0 && !on_platform && gap(house) <= 5.6f && gap(house) < gap(floor_tree);
    const auto tree = on_platform ? platform.tree(left_platform ? room.left : room.right, room.near, left_platform)
                                  : by_house ? house : floor_tree;
    const auto& previous = photo_.previous_position;
    const bool at_photo_spot = on_platform || (std::abs(position[1] - room.floor) < 0.35f &&
        (by_house || gap(floor_tree) <= (floor_tree.scale == 1.0f ? 4.7f : 3.2f)));
    const bool still = at_photo_spot && bus.inputs.controls == 0xFF && heading == photo_.previous_heading &&
        std::hypot(position[0] - previous[0], position[1] - previous[1], position[2] - previous[2]) < 0.015f;
    photo_.frame = frame;
    photo_.previous_position = position;
    photo_.previous_heading = heading;
    // Keep a front-facing view while the fighter walks down the steps.
    // Cabinet controls and the original animation still run normally.
    const bool on_left_terrace = room.mirror_platform && position[0] < (room.left + room.right) * 0.5f;
    const float terrace_x = on_left_terrace ? reflected_x : position[0];
    const float leftward = std::sin(facing) * (on_left_terrace ? -1.0f : 1.0f), outward = -std::cos(facing);
    const bool toward_left_stairs = terrace_x <= platform.left + 1.25f && leftward > 0.5f;
    const bool toward_far_stairs = position[2] >= platform.far - 1.25f && outward > 0.5f;
    if (platform.stair_run > 0 &&
        terrace_x >= platform.left - platform.stair_run - 0.5f && terrace_x <= room.right &&
        position[2] >= room.near && position[2] <= platform.far + platform.stair_run + 0.5f &&
        position[1] >= room.floor - 0.05f && position[1] <= room.floor + platform.rise + 0.25f &&
        (toward_left_stairs || toward_far_stairs) && (bus.inputs.controls & 0x0F) == 0x0F &&
        (bus.inputs.controls & 0xF0) != 0xF0) {
        photo_.position = position;
        photo_.tree = platform.tree(on_left_terrace ? room.left : room.right, room.near, on_left_terrace);
        photo_.heading = facing;
        photo_.house = false;
        if (photo_.mirrored_stairs != on_left_terrace ||
            ((photo_.stairs != StairView::left || !toward_left_stairs) &&
             (photo_.stairs != StairView::far || !toward_far_stairs))) {
            photo_.stairs = toward_left_stairs && (!toward_far_stairs || leftward >= outward)
                ? StairView::left : StairView::far;
        }
        photo_.mirrored_stairs = on_left_terrace;
        photo_.still_frames = 0;
        photo_.blend_frames = std::min(photo_.blend_frames + 2, kPhotoBlendFrames);
        return;
    }
    photo_.still_frames = still ? std::min(photo_.still_frames + 1, kPhotoStillFrames) : 0;
    if (photo_.still_frames == kPhotoStillFrames) {
        if (!photo_.blend_frames) {
            photo_.position = position;
            photo_.tree = tree;
            photo_.heading = facing;
            photo_.stairs = StairView::none;
            photo_.house = by_house;
        }
        photo_.blend_frames = std::min(photo_.blend_frames + 1, kPhotoBlendFrames);
    } else {
        photo_.blend_frames = std::max(photo_.blend_frames - 2, 0);
    }
}

void TestCourse::clear_photo_banner(TilegenRenderer& tilegen) const {
    if (section_ != kCorridor || !gate_ready_ || leaving_ || photo_.stairs != StairView::none ||
        photo_.blend_frames != kPhotoBlendFrames) return;
    // The arcade's two-line gate banner can cover hats when a standing
    // fighter warms up. The clock and player HUD are above this band.
    tilegen.clear_top_rows(96, 172);
}

bool TestCourse::native_map_open(const TilegenRenderer& tilegen) const {
    const auto top = tilegen.top();
    const auto border_colour = [](uint32_t p) {
        return ((p >> 16) & 255u) > 160 && ((p >> 8) & 255u) > 80 && (p & 255u) < 80;
    };
    return border_colour(top[230 * TilegenRenderer::kWidth + 343]) &&
           border_colour(top[377 * TilegenRenderer::kWidth + 400]);
}

void TestCourse::paint_native_map(Bus& bus, const TilegenRenderer& tilegen, std::span<uint32_t> pixels,
                                  int width, int offset_x, bool composed) const {
    const auto* room = layout();
    if (!room || bus.read8(kGameMode) != 7 || bus.read8(kAreaId) != area_id(section_) || width <= 0 ||
        pixels.size() < static_cast<size_t>(width) * TilegenRenderer::kHeight) return;

    // The arcade draws this yellow frame only while its in-game map is open.
    // Read the finished 2D layer, not the Start input: the frame persists
    // after the button is released and also follows save-state restoration.
    if (!native_map_open(tilegen)) return;

    // Keep the arcade's frame and draw the authored Area inside it. The map
    // uses the same world coordinates as collision and the live actors.
    constexpr int panel_x = 348, panel_y = 236, panel_w = 136, panel_h = 136;
    constexpr uint32_t floor = 0x69346E42, wall = 0xC050B35E;
    constexpr uint32_t gate = 0xFFFFC449, enemy = 0xFFFF4B40, player = 0xFF2C72FF;
    const auto put = [&](int x, int y, uint32_t colour) {
        x += offset_x;
        if (x < 0 || x >= width || y < 0 || y >= TilegenRenderer::kHeight) return;
        uint32_t& dest = pixels[static_cast<size_t>(y) * width + x];
        const uint32_t alpha = colour >> 24;
        const auto channel = [&](int shift) {
            const uint32_t source = ((colour >> shift) & 255u) * alpha / 255u;
            const uint32_t below = composed ? ((dest >> shift) & 255u) * (255u - alpha) / 255u : 0u;
            return (source + below) << shift;
        };
        dest = (composed ? 0xFF000000u : alpha << 24) | channel(16) | channel(8) | channel(0);
    };
    const auto fill = [&](int x0, int y0, int x1, int y1, uint32_t colour) {
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) put(x, y, colour);
    };
    const float scale = std::min(122.0f / (room->right - room->left), 122.0f / (room->far - room->near));
    const int map_w = static_cast<int>(std::lround((room->right - room->left) * scale));
    const int map_h = static_cast<int>(std::lround((room->far - room->near) * scale));
    const int x0 = panel_x + (panel_w - map_w) / 2, y0 = panel_y + (panel_h - map_h) / 2;
    const auto point = [&](float x, float z) {
        return std::pair{static_cast<int>(std::lround(static_cast<float>(x0) + (x - room->left) * scale)),
                         static_cast<int>(std::lround(static_cast<float>(y0) + (room->far - z) * scale))};
    };
    fill(x0, y0, x0 + map_w, y0 + map_h, floor);
    if (section_ == kCorridor) {
        if (room->platform.rise > 0) {
            const auto [right_x, far_y] = point(room->platform.left, room->platform.far);
            fill(right_x, far_y, x0 + map_w - 1, y0 + map_h - 1, 0xA0477955);
            if (room->mirror_platform) {
                const auto [left_x, ignored] = point(room->left + room->right - room->platform.left,
                                                     room->platform.far);
                (void)ignored;
                fill(x0 + 1, far_y, left_x, y0 + map_h - 1, 0xA0477955);
            }
        }
        if (room->decor.house_z != 0) {
            const float middle = (room->left + room->right) * 0.5f;
            const auto [hx0, hy0] = point(middle - 2.4f, room->decor.house_z + 2.4f);
            const auto [hx1, hy1] = point(middle + 2.4f, room->decor.house_z - 2.4f);
            fill(hx0, hy0, hx1, hy1, 0xC0A77745);
        }
        const auto tree = room->decor.trees(room->left, room->near, room->right, room->far)[0];
        const auto [tx, ty] = point(tree.x, tree.z);
        fill(tx - 2, ty - 2, tx + 2, ty + 2, 0xC071C04D);
    }
    fill(x0, y0, x0 + map_w, y0, wall);
    fill(x0, y0 + map_h, x0 + map_w, y0 + map_h, wall);
    fill(x0, y0, x0, y0 + map_h, wall);
    fill(x0 + map_w, y0, x0 + map_w, y0 + map_h, wall);
    const auto [gate_left, unused_z] = point(room->gate_left, room->far);
    const auto [gate_right, gate_z] = point(room->gate_right, room->far);
    (void)unused_z;
    fill(gate_left, gate_z, gate_right, gate_z + 1, gate);

    const auto mark = [&](uint32_t base, uint32_t colour) {
        if (!bus.read8(base) || !bus.read16(base + 0x3F02)) return;
        const float x = std::bit_cast<float>(bus.read32(base + 0x10));
        const float z = std::bit_cast<float>(bus.read32(base + 0x18));
        if (!std::isfinite(x) || !std::isfinite(z) || x < room->left || x > room->right ||
            z < room->near || z > room->far) return;
        const auto [px, py] = point(x, z);
        fill(px - 2, py - 2, px + 2, py + 2, 0xD0101C25);
        fill(px - 1, py - 1, px + 1, py + 1, colour);
    };
    for (uint32_t i = 0; i < 16; ++i) mark(0x1B0000 + i * 0x4000, enemy);
    for (uint32_t i = 0; i < 4; ++i) mark(0x1A0000 + i * 0x4000, player);
}

Mat4 TestCourse::photo_view(const TestCourseLayout& room, const Mat4& native_view, const Mat4& world) const {
    const auto [x, y, z] = photo_.position;
    const auto [tree_x, tree_z, tree_scale, elevation] = photo_.tree;
    const bool house = photo_.house;
    const float dx = tree_x - x, dz = tree_z - z;
    // Keep the eye in front of the fighter. If the tree and fighter line
    // up, move around to one side so their silhouettes remain visible.
    float angle = photo_.heading + std::numbers::pi_v<float>;
    const float along = dx * std::sin(angle) + dz * std::cos(angle);
    const float across = dx * std::cos(angle) - dz * std::sin(angle);
    const float gap = std::hypot(dx, dz);
    const float alignment = std::abs(along) / std::max(gap, 0.01f);
    const float max_offset = std::lerp(1.15f, 0.75f, std::clamp((gap - 1.7f) / 1.2f, 0.0f, 1.0f));
    const float offset = std::clamp((alignment - 0.58f) / 0.42f, 0.0f, 1.0f) * max_offset;
    angle -= std::copysign(offset, across * std::copysign(1.0f, along));
    auto eye_position = [&](float azimuth) {
        const float eye_dx = std::sin(azimuth), eye_dz = std::cos(azimuth);
        const float distance = (house ? 5.8f : elevation > 0 ? 4.35f : std::lerp(3.0f, 8.6f, tree_scale)) +
            std::max(0.0f, dx * eye_dx + dz * eye_dz) * (house ? 0.5f : 0.95f);
        return std::array{std::clamp(x + distance * eye_dx, room.left + 0.6f, room.right - 0.6f),
                          // Look up at the fighter's face when the idle pose
                          // tucks the chin behind the raised guard.
                          y + (house ? 1.40f : elevation > 0 ? 0.80f : std::lerp(1.1f, 2.45f, tree_scale)),
                          std::clamp(z + distance * eye_dz, room.near + 0.6f, room.far - 0.6f)};
    };
    auto eye_at = eye_position(angle);
    const bool stairs = photo_.stairs != StairView::none;
    const float target_x = std::lerp(x, tree_x, stairs ? 0.22f : house ? 0.51f : 0.45f);
    const float target_z = std::lerp(z, tree_z, stairs ? 0.32f : house ? 0.51f : 0.45f);
    const float stair_side = photo_.mirrored_stairs ? 1.0f : -1.0f;
    if (photo_.stairs == StairView::left) {
        eye_at = {x + stair_side * 4.4f, y + 0.78f, std::max(room.near + 0.6f, z - 1.30f)};
    } else if (photo_.stairs == StairView::far) {
        eye_at = {x + stair_side * 1.30f, y + 0.78f, z + 4.4f};
    } else if (tree_scale < 1.0f || house) {
        // A fighter can face straight into the corner. Find an angle with
        // room for the shot, keeping the eye on the fighter's front side.
        const float front = photo_.heading + std::numbers::pi_v<float>;
        auto score = [&](const std::array<float, 3>& eye) {
            const float ex = eye[0] - x, ez = eye[2] - z;
            const float depth = std::hypot(ex, ez);
            const float frontal = (ex * std::sin(front) + ez * std::cos(front)) / std::max(0.01f, depth);
            const float side = std::abs(ex * dz - ez * dx) / std::max(0.01f, depth);
            const float aim_x = target_x - eye[0], aim_z = target_z - eye[2];
            const float aim_length = std::hypot(aim_x, aim_z);
            auto extent = [&](float subject_x, float subject_z, float radius) {
                const float sx = subject_x - eye[0], sz = subject_z - eye[2];
                const float ahead = sx * aim_x + sz * aim_z;
                const float across = std::abs(sx * aim_z - sz * aim_x);
                return (across + radius * aim_length) / std::max(0.01f, ahead);
            };
            const float frame_width = std::max(extent(x, z, 0.55f), extent(tree_x, tree_z, house ? 2.4f : 0.92f));
            if (house) {
                // Frame the whole roof and prefer the front of the house,
                // while keeping the camera-to-fighter line clear of it.
                const float t = std::clamp((dx * ex + dz * ez) / std::max(0.01f, depth * depth), 0.0f, 1.0f);
                const float clearance = std::hypot(dx - t * ex, dz - t * ez);
                const float depth_gap = std::abs(dx * ex + dz * ez) / std::max(0.01f, depth);
                return 3.4f * frontal + std::clamp((tree_z - eye[2]) * 0.55f, -2.8f, 2.8f) -
                    depth_gap * 0.65f - std::max(0.0f, 2.7f - clearance) * 6.0f -
                    std::max(0.0f, frame_width - 0.55f) * 10.0f;
            }
            return std::min(5.5f, depth) * 0.65f + frontal * (elevation > 0 ? 2.9f : 2.0f) + std::min(side, 1.5f) -
                std::max(0.0f, frame_width - 0.48f) * 8.0f;
        };
        for (float turn : {-1.25f, -0.85f, -0.45f, 0.0f, 0.45f, 0.85f, 1.25f}) {
            const auto candidate = eye_position(front + turn);
            if (score(candidate) > score(eye_at)) eye_at = candidate;
        }
        if (house) {
            for (float azimuth : {-2.65f, -2.15f, -1.65f, 1.65f, 2.15f, 2.65f}) {
                const auto candidate = eye_position(azimuth);
                if (score(candidate) > score(eye_at)) eye_at = candidate;
            }
        }
    }
    const auto [eye_x, eye_y, eye_z] = eye_at;
    const float target_y = stairs ? std::lerp(y + 1.15f, room.floor + elevation + 2.0f, 0.35f) :
        room.floor + elevation + (house ? 2.32f : elevation > 0 ? 1.52f : std::lerp(0.6f, 2.9f, tree_scale));
    const float photo_yaw = std::atan2(target_x - eye_x, target_z - eye_z);
    const float photo_pitch = std::atan2(target_y - eye_y, std::hypot(target_x - eye_x, target_z - eye_z));

    const float native_yaw = std::atan2(-native_view.m[2], -native_view.m[10]);
    const float native_pitch = std::atan2(-native_view.m[6], std::hypot(native_view.m[2], native_view.m[10]));
    const float t = static_cast<float>(photo_.blend_frames) / kPhotoBlendFrames;
    const float weight = t * t * (3 - 2 * t);
    const float yaw = native_yaw + std::remainder(photo_yaw - native_yaw, kTurn) * weight;
    const float pitch = std::lerp(native_pitch, photo_pitch, weight);
    const float s = std::sin(yaw), c = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
    Mat4 view{{-c, -s * sp, -s * cp, 0, 0, cp, -sp, 0, s, -c * sp, -c * cp, 0, 0, 0, 0, 1}};

    // Orbit the subject as the camera changes sides, instead of sliding
    // through it on the way to the other side.
    const float native_distance = std::max(1.0f, -(native_view.m[2] * target_x + native_view.m[6] * target_y +
                                                   native_view.m[10] * target_z + native_view.m[14]));
    const float photo_distance = std::hypot(target_x - eye_x, target_y - eye_y, target_z - eye_z);
    const float radius = std::lerp(native_distance, photo_distance, weight);
    const std::array eye{
        std::lerp(world.m[12] - native_view.m[2] * native_distance, target_x, weight) + view.m[2] * radius,
        std::lerp(world.m[13] - native_view.m[6] * native_distance, target_y, weight) + view.m[6] * radius,
        std::lerp(world.m[14] - native_view.m[10] * native_distance, target_z, weight) + view.m[10] * radius};
    for (int row = 0; row < 3; ++row)
        view.m[12 + row] = -(view.m[row] * eye[0] + view.m[4 + row] * eye[1] + view.m[8 + row] * eye[2]);
    return view;
}

std::optional<Real3dSceneBuilder::TestRoom> TestCourse::render_room(Bus& bus, const TilegenRenderer& tilegen) const {
    const auto* room = layout();
    if (!room) return std::nullopt;
    // The game writes this world-to-eye matrix after updating its camera.
    constexpr uint32_t kView = 0x11DAC0;
    Mat4 view = Mat4::identity();
    for (uint32_t col = 0; col < 4; ++col)
        for (uint32_t row = 0; row < 3; ++row)
            view.m[col * 4 + row] = std::bit_cast<float>(bus.read32(kView + (col * 3 + row) * 4));
    Real3dSceneBuilder::TestRoom scene{room->left, room->near, room->right, room->far, room->floor,
                                      room->gate_left, room->gate_right, view, section_ == kCorridor,
                                      gate_ready_, leaving_, {}, room->platform, room->decor, room->mirror_platform};
    scene.radar_open = native_map_open(tilegen);
    const auto radar_marker = [&](uint32_t base, bool player) {
        if (!bus.read8(base) || !bus.read16(base + 0x3F02)) return;
        const float x = std::bit_cast<float>(bus.read32(base + 0x10));
        const float z = std::bit_cast<float>(bus.read32(base + 0x18));
        if (std::isfinite(x) && std::isfinite(z) && x >= room->left && x <= room->right &&
            z >= room->near && z <= room->far)
            scene.radar_markers.push_back({x, z, player});
    };
    for (uint32_t i = 0; i < 16; ++i) radar_marker(0x1B0000 + i * 0x4000, false);
    for (uint32_t i = 0; i < 4; ++i) radar_marker(0x1A0000 + i * 0x4000, true);
    if (section_ == kCorridor && photo_.blend_frames) {
        const Mat4 world = inverse_view(view);
        scene.view = photo_view(*room, view, world);
        scene.photo_transform = scene.view * world;
        scene.hide_gate_arrow = (photo_.tree.elevation > 0 || photo_.house) && photo_.blend_frames == kPhotoBlendFrames;
        if (photo_.stairs == StairView::none) {
            const float t = static_cast<float>(photo_.blend_frames) / kPhotoBlendFrames;
            scene.photo_subject = Real3dSceneBuilder::TestRoom::PhotoSubject{photo_.position, t * t * (3 - 2 * t)};
        }
    }
    return scene;
}

void TestCourse::read_progress(Bus& bus) {
    saved_corridor_grid_ = 0;
    saved_corridor_layout_ = nullptr;
    if (bus.read32(kProgress) != kProgressMagic) {
        section_ = 0;
        gate_ready_ = leaving_ = false;
        return;
    }
    for (uint32_t i = 0; i < area_entries_.size(); ++i)
        area_entries_[i] = bus.read32(kProgress + 4 + i * 4);
    native_grid_ = bus.read32(kProgress + 20);
    native_gate_flags_ = bus.read32(kProgress + 24);
    native_gate_mapping_ = bus.read8(kProgress + 28);
    section_ = bus.read8(kProgress + 29);
    if (section_ == kCorridor) {
        const uint32_t data = bus.read32(kCourseDataMarker);
        const uint32_t grid = bus.read32(kGrid);
        if (data == kLegacyCourseData || grid == kLegacyCorridorGrid) {
            saved_corridor_grid_ = kLegacyCorridorGrid;
            saved_corridor_layout_ = &kLegacyCorridor;
        } else if (data == kSingleTerraceData || data == kMirroredTerraceData) {
            saved_corridor_grid_ = test_course_data::corridor_base;
            saved_corridor_layout_ = data == kSingleTerraceData ? &kSingleTerraceCorridor : &kPriorMirroredCorridor;
        } else if (data == kOffsetTreeData) {
            saved_corridor_grid_ = test_course_data::corridor_base;
            saved_corridor_layout_ = &kOffsetTreeCorridor;
        }
    }
    gate_ready_ = bus.read8(kProgress + 30) != 0;
    leaving_ = bus.read8(kProgress + 31) != 0;
}

void TestCourse::write_progress(Bus& bus) const {
    bus.write32(kProgress, section_ ? kProgressMagic : 0);
    if (!section_) return;
    for (uint32_t i = 0; i < area_entries_.size(); ++i)
        bus.write32(kProgress + 4 + i * 4, area_entries_[i]);
    bus.write32(kProgress + 20, native_grid_);
    bus.write32(kProgress + 24, native_gate_flags_);
    bus.write8(kProgress + 28, native_gate_mapping_);
    bus.write8(kProgress + 29, section_);
    bus.write8(kProgress + 30, static_cast<uint8_t>(gate_ready_));
    bus.write8(kProgress + 31, static_cast<uint8_t>(leaving_));
}

void TestCourse::restore(Bus& bus) {
    if (!section_) return;
    bus.write32(entry(area_id(kCorridor)), area_entries_[0]);
    bus.write32(entry(area_id(kCorridor)) + 4, area_entries_[1]);
    bus.write32(entry(area_id(kBoss)), area_entries_[2]);
    bus.write32(entry(area_id(kBoss)) + 4, area_entries_[3]);
    if (native_grid_ < 0x800000) bus.write32(kGrid, native_grid_);
    if (const uint32_t gate = gate_object(bus)) {
        bus.write32(gate, native_gate_flags_);
        bus.write8(bus.read32(kObjectTable) + 24321, native_gate_mapping_);
    }
    bus.write32(kAreaTimerFlags, bus.read32(kAreaTimerFlags) & ~kPauseAreaTimer);
    section_ = 0;
    leaving_ = false;
    gate_ready_ = false;
    write_progress(bus);
}

void TestCourse::load_course_data(Bus& bus) const {
    if (!saved_corridor_grid_ && bus.read32(kCourseDataMarker) != kCourseDataMagic) {
        copy_to_ram(bus, test_course_data::corridor_base, test_course_data::corridor_data);
        bus.write32(kCourseDataMarker, kCourseDataMagic);
    }
    // Leave a previously saved fight's live script and spawn lists intact.
    if (section_ != kBoss && bus.read32(kBossDataMarker) != kPhoenixBossData) {
        copy_to_ram(bus, test_course_data::boss_base, test_course_data::boss_data);
        bus.write32(kBossDataMarker, kPhoenixBossData);
    }
}

void TestCourse::prepare(Bus& bus, uint8_t section) {
    bus.write8(kRoadDoorsRestored, 0);
    // Entering from the live road leaves its timer and position checks on.
    // The course supplies its own gate clock and uses its authored bounds.
    bus.write32(kAreaTimerFlags, bus.read32(kAreaTimerFlags) | kPauseAreaTimer);
    native_grid_ = bus.read32(kGrid);
    if (const uint32_t gate = gate_object(bus)) {
        native_gate_flags_ = bus.read32(gate);
        native_gate_mapping_ = bus.read8(bus.read32(kObjectTable) + 24321);
    }
    const uint32_t corridor = entry(area_id(kCorridor)), boss = entry(area_id(kBoss));
    area_entries_ = {bus.read32(corridor), bus.read32(corridor + 4), bus.read32(boss), bus.read32(boss + 4)};
    const uint32_t setup = bus.read32(entry(kResume));
    // A player can open the side gate while the road encounter is active.
    // Run the native actor and item cleanup before loading the course.
    bus.write32(kCourseSetup, 0x020F0400);
    // Load the road's base texture set before the stage-specific variants.
    copy_native_record(bus, kCourseSetup + 4, kRoadTextureRecord, 8);
    copy_native_record(bus, kCourseSetup + 12, setup, 0x84);
    bus.write32(corridor, section == kCorridor ? kCourseSetup : setup);
    bus.write32(corridor + 4, test_course_data::corridor_script);
    bus.write32(boss, section == kBoss ? kCourseSetup : setup);
    bus.write32(boss + 4, test_course_data::boss_script);
    load_course_data(bus);
}

void TestCourse::enter(recomp::Context& context) {
    auto& bus = context.bus;
    auto& requested = context.cpu.gpr[3];
    read_progress(bus);
    const uint8_t corridor = area_id(kCorridor), boss = area_id(kBoss);
    const bool entering_gate = requested == corridor && side_gate_state(bus) == SideGateState::entering;
    const uint32_t remote_script = linked_ ? bus.read32(kReceivedScript) : 0;
    const bool joining_course = linked_ && bus.read8(kReceivedStage) == 7 && bus.read8(kReceivedArea) == requested &&
        ((requested == corridor && remote_script == test_course_data::corridor_script) ||
         (requested == boss && remote_script == test_course_data::boss_script));
    const bool start = !section_ && bus.read8(kGameMode) == 7 && (entering_gate || joining_course);
    if (start) {
        set_side_gate_state(bus, SideGateState::used);
        prepare(bus, requested == corridor ? kCorridor : kBoss);
    } else if (!section_ && requested == kStart) {
        set_side_gate_state(bus, SideGateState::idle);
        bus.write32(kSideGateFrame, 0);
    }

    if (requested == boss && section_ == kCorridor) {
        // An older save in Area 1 can still take the new route into Area 2.
        load_course_data(bus);
        bus.write32(entry(boss) + 4, test_course_data::boss_script);
    }
    if (start || (requested == boss && section_ == kCorridor)) {
        section_ = requested == corridor ? kCorridor : kBoss;
        leaving_ = false;
        gate_ready_ = false;
        bus.write32(kScheduledExit, 0);
        write_progress(bus);
        if (report_) std::printf("spikeout: test course Area %d\n", section_ == kCorridor ? 1 : 2);
    } else if (section_ && requested != kResults && requested != area_id(section_)) {
        const bool resumed = requested == kResume;
        restore(bus);
        if (resumed) {
            set_side_gate_state(bus, SideGateState::used);
            restore_stage_one_scenery(bus);
            if (report_) std::printf("spikeout: test course complete, continuing in original Area 86\n");
        }
    }
}

void TestCourse::check_side_gate_hit(recomp::Context& context) const {
    const auto& registers = context.cpu.gpr;
    const uint32_t wall = registers[28];
    if (std::ranges::none_of(kRearFencePanels, [wall](uint32_t panel) {
            return wall == panel || wall == panel + kFenceBaseOffset;
        })) return;

    auto& bus = context.bus;
    if (!on_road(bus) || bus.read8(kRequestedArea)) return;
    const auto state = side_gate_state(bus);
    if (state == SideGateState::used || state == SideGateState::scheduled || state == SideGateState::entering)
        return;
    const uint32_t fighter = registers[14];
    if (fighter < 0x1A0000 || fighter >= 0x1B0000 || (fighter & 0x3FFF) ||
        (bus.read32(fighter) & 2)) return;
    // This is the same active attack hitbox check used by the native gate.
    if (std::rotl(bus.read32(fighter + 0x1BE8), static_cast<int>(registers[26] & 31)) & 0x80000000u)
        set_side_gate_state(bus, SideGateState::hit);
}

void TestCourse::update_side_gate(Bus& bus, uint64_t frame) const {
    if (!on_road(bus)) {
        if (linked_) {
            const uint32_t link_state = kOutgoingCabinet + kLinkGateState;
            const uint8_t signal = bus.read8(link_state);
            if (signal == kLinkGateReady || signal == kLinkGateHit || signal == kLinkSideGateUsed)
                bus.write8(link_state, 0);
        }
        return;
    }
    const auto remote = linked_ ? linked_gate(bus, kResume) : LinkedGate{};
    if (side_gate_state(bus) == SideGateState::entering) return;
    if (remote.side_gate_used) set_side_gate_state(bus, SideGateState::used);
    const auto state = side_gate_state(bus);
    if (state == SideGateState::used) {
        if (linked_)
            bus.write8(kOutgoingCabinet + kLinkGateState, kLinkSideGateUsed);
        return;
    }
    if (bus.read8(kRequestedArea)) return;

    bool enter_gate = state == SideGateState::hit;
    if (linked_) {
        const uint32_t now = static_cast<uint32_t>(frame);
        uint32_t scheduled = state == SideGateState::scheduled ? bus.read32(kSideGateFrame) : 0;
        if (remote.exit_frame && (!scheduled || remote.exit_frame < scheduled)) scheduled = remote.exit_frame;
        if (!scheduled && enter_gate) scheduled = now + kExitLeadFrames;
        if (scheduled) {
            set_side_gate_state(bus, SideGateState::scheduled);
            bus.write32(kSideGateFrame, scheduled);
            bus.write8(kOutgoingCabinet + kLinkGateState, kLinkGateHit);
            bus.write32(kOutgoingCabinet + kLinkExitFrame, scheduled);
        }
        enter_gate = scheduled && now >= scheduled;
    }
    if (!enter_gate) return;

    set_side_gate_state(bus, SideGateState::entering);
    if (linked_) bus.write8(kOutgoingCabinet + kLinkGateState, 0);
    bus.write8(kRequestedArea, area_id(kCorridor));
    if (report_) std::printf("spikeout: coastal road side gate hit at frame %llu\n", static_cast<unsigned long long>(frame));
}

void TestCourse::frame_end(Bus& bus, uint64_t frame) {
    if (!enabled_) return;
    read_progress(bus);
    if (section_) load_course_data(bus);
    const uint8_t mode = bus.read8(kGameMode), area = bus.read8(kAreaId);
    if (linked_) {
        // The master sends script addresses and the Area number to cabinets
        // that join in progress. Each cabinet needs the course bytes locally.
        if (bus.read32(entry(kResume))) load_course_data(bus);
        if (mode == 7 && bus.read8(kStageId) == 7) {
            const uint32_t script = bus.read32(kAreaScript);
            const uint8_t received = script == test_course_data::corridor_script && area == area_id(kCorridor) ? kCorridor :
                script == test_course_data::boss_script && area == area_id(kBoss) ? kBoss : 0;
            if (received && received != section_) {
                if (!section_) prepare(bus, received);
                set_side_gate_state(bus, SideGateState::used);
                section_ = received;
                gate_ready_ = leaving_ = false;
                bus.write32(kScheduledExit, 0);
                write_progress(bus);
                if (report_) std::printf("spikeout: linked cabinet entered test course Area %d\n", section_ == kCorridor ? 1 : 2);
            } else if (section_ && area == kResume) {
                restore(bus);
                restore_stage_one_scenery(bus);
            }
        }
    }
    if (!section_) {
        const bool on_resumed_road = bus.read8(kGameMode) == 7 && bus.read8(kStageId) == 7 &&
            bus.read8(kAreaId) == kResume && bus.read8(kProgress + 29) == kBoss && bus.read8(kProgress + 31) == 1;
        if (on_resumed_road) set_side_gate_state(bus, SideGateState::used);
        update_side_gate(bus, frame);
        if (!on_resumed_road) return;
        // 0.1.42 can be resumed with enemies already waiting behind a
        // disabled automatic door. It used the longer road results script.
        if (!bus.read8(kRoadDoorsRestored) && bus.read32(kRoadRouteScript + 68) == kRoadResumeRecord)
            restore_road_doors(bus);
        // Pre-0.1.42 transitions leave their exit script in save-state RAM.
        if (bus.read32(kRouteScript + 28) == kRoadResumeRecord) {
            const uint32_t previous = bus.read32(kSavedAreaScript);
            if (previous) {
                if (bus.read32(kAreaScript) == kSceneryScript) bus.write32(kAreaScript, previous);
                bus.write32(kSavedAreaScript, 0);
                bus.write32(kRouteScript + 28, 0);
                return;
            }
            const uint32_t script = bus.read32(kAreaScript);
            if (!script) return;
            restore_stage_one_scenery(bus);
            bus.write32(add_road_scenery(bus, kSceneryScript), 0);
            bus.write32(kSavedAreaScript, script);
            bus.write32(kAreaScript, kSceneryScript);
            if (report_) std::printf("spikeout: reloading scenery in an earlier test course save\n");
        }
        return;
    }
    if (mode != 7) {
        if (linked_ && mode == 5) return;
        restore(bus);
        return;
    }
    if (area != area_id(section_)) return;
    if (leaving_ && section_ == kBoss) return;
    const bool phoenix = section_ == kBoss && bus.read32(kBossDataMarker) == kPhoenixBossData;
    if ((linked_ || phoenix) && !leaving_) {
        // A late cabinet takes the current encounter script without running
        // Area setup. Apply the same native enemy profile as setup action 31
        // before its next enemy spawns.
        install_enemy_profile(bus, phoenix);
    }
    if (section_ == kCorridor)
        bus.write32(kGrid, saved_corridor_grid_ ? saved_corridor_grid_ : test_course_data::corridor_base);
    else
        bus.write32(kGrid, test_course_data::boss_base);
    const uint32_t gate = gate_object(bus);
    if (!gate || leaving_) return;
    const uint32_t phase = bus.read32(kAreaPhase);
    const uint32_t flags = bus.read32(gate);
    const uint8_t next_area = section_ == kCorridor ? area_id(kBoss) : kResume;
    const LinkedGate remote = linked_ ? linked_gate(bus, area) : LinkedGate{};
    const bool local_ready = (phase & kGatePhase) != 0;
    if (!gate_ready_ && (local_ready || remote.ready)) {
        // Re-arm the same native gate slot independently for each Area.
        if (!local_ready) {
            bus.write32(kAreaPhase, phase | kGatePhase);
            bus.write16(kAreaElapsed, 0);
            bus.write16(kPlayerTime, kGateTime);
            // Match the native gate-arrow command on cabinets that learned
            // about the countdown through the link.
            const uint32_t camera = bus.read32(kCameraTask);
            const uint32_t script = section_ == kCorridor ? test_course_data::corridor_script :
                (phoenix ? test_course_data::boss_script : kLegacyBossScript);
            copy_native_record(bus, camera + kCameraGateTarget, script - 12, 12);
            bus.write32(camera, (bus.read32(camera) & ~0x01000000u) | 0x00800000u);
        }
        if (linked_) bus.write8(kOutgoingCabinet + kLinkGateState, kLinkGateReady);
        bus.write32(gate, (flags & ~(kGateHit | kGateBroken)) | 0x01501000u);
        const uint32_t table = bus.read32(kObjectTable);
        bus.write8(table + 24321, kGateObject);
        gate_ready_ = true;
        write_progress(bus);
        if (report_) std::printf("spikeout: test course gate open for attack\n");
        return;
    }
    if (!gate_ready_) return;
    const bool hit = (flags & (kGateHit | kGateBroken)) != 0;
    bool exit = hit;
    if (linked_) {
        // A gate hit is local. Give the arcade ring time to carry the hit
        // to every cabinet, then start results on the agreed simulation frame.
        const uint32_t now = static_cast<uint32_t>(frame);
        uint32_t scheduled = bus.read32(kScheduledExit);
        if (remote.exit_frame && (!scheduled || remote.exit_frame < scheduled)) scheduled = remote.exit_frame;
        if (!scheduled && hit) scheduled = now + kExitLeadFrames;
        if (scheduled) {
            bus.write32(kScheduledExit, scheduled);
            bus.write8(kOutgoingCabinet + kLinkGateState, kLinkGateHit);
            bus.write32(kOutgoingCabinet + kLinkExitFrame, scheduled);
        }
        exit = scheduled && now >= scheduled;
    }
    if (exit) {
        // Process the attack once through the original results Area.
        if (linked_) bus.write8(kOutgoingCabinet + kLinkGateState, 0);
        const bool road = next_area == kResume;
        const uint8_t exit_script[] = {
            2, 0x2C, 12, 7, 0, 0, 0, 2, 0xFF, 0, 0, 0,
            2, 0x2D, 8, 1, 0, 0, 0, 0,
            2, 0x33, 4, static_cast<uint8_t>(road ? 1 : 2),
            2, 0x34, 4, static_cast<uint8_t>(road ? 0x2F : 0x30),
            2, 0x35, 4, next_area, 0, 0, 0, 0,
        };
        const uint32_t route = road ? kRoadRouteScript : kRouteScript;
        uint32_t script = route;
        if (road) {
            // The first road fighters are created while the boss Area's exit
            // script is still running. Their spawn and AI need the road grid.
            if (native_grid_ < 0x800000) bus.write32(kGrid, native_grid_);
            script = add_road_scenery(bus, script);
            // Start at the last part of the native camera sequence. Its
            // earlier shots follow the original Area's route to the exit.
            bus.write32(script, 0x020A0808);
            bus.write32(script + 4, kRoadCameraHandoff);
            script += 8;
            // The original Area queues the road's first group before results.
            copy_native_record(bus, script, kRoadEncounterRecords, 12);
            script += 12;
            bus.write32(kRouteScript + 28, 0); // Clear the legacy handoff marker.
        }
        copy_to_ram(bus, script, exit_script);
        bus.write32(kAreaScript, route);
        gate_ready_ = true;
        leaving_ = true;
        write_progress(bus);
        if (report_) std::printf("spikeout: test course gate hit, entering results\n");
    } else if (local_ready) {
        // Track time using the game's Area clock while the inherited Area
        // timer is paused. Unpausing it earlier also enables the old map's
        // position checks, which can teleport a fighter back to its spawn.
        const uint16_t elapsed = bus.read16(kAreaElapsed);
        if (elapsed < kGateTime) {
            const uint32_t timer_flags = bus.read32(kAreaTimerFlags);
            // Continue resets the gate clock before fighter selection. Wait
            // until it ticks again, since the pause bit also locks admission.
            if (elapsed != 0 && !(timer_flags & kPauseAreaTimer))
                bus.write32(kAreaTimerFlags, timer_flags | kPauseAreaTimer);
            bus.write16(kPlayerTime, static_cast<uint16_t>(kGateTime - elapsed));
        } else if (bus.read32(kAreaTimerFlags) & kPauseAreaTimer) {
            // Let the native timer reach zero and perform its normal timeout.
            bus.write16(kPlayerTime, 1);
            bus.write32(kAreaTimerFlags, bus.read32(kAreaTimerFlags) & ~kPauseAreaTimer);
        }
    }
}

} // namespace m3::games
