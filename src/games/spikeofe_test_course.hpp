#pragma once

#include "runtime/real3d_scene.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace m3 {
class Bus;
class TilegenRenderer;
}
namespace recomp {
class Context;
}

namespace m3::games {

struct TestCourseLayout {
    float left, near, right, far, floor, gate_left, gate_right;
    Real3dSceneBuilder::TestRoom::Platform platform;
    Real3dSceneBuilder::TestRoom::Decor decor;
    bool mirror_platform = false;
};

class TestCourse {
public:
    static uint64_t network_tag();
    void install(recomp::Context& context, bool report = true, bool linked = false);
    void frame_end(Bus& bus, uint64_t frame);
    void update_photo_camera(Bus& bus, uint64_t frame, std::size_t player);
    void clear_photo_banner(TilegenRenderer& tilegen) const;
    void paint_native_map(Bus& bus, const TilegenRenderer& tilegen, std::span<uint32_t> pixels,
                       int width, int offset_x = 0,
                       bool composed = false) const;
    bool active() const { return section_ != 0; }
    std::optional<Real3dSceneBuilder::TestRoom> render_room(Bus& bus, const TilegenRenderer& tilegen) const;

private:
    const TestCourseLayout* layout() const;
    bool native_map_open(const TilegenRenderer& tilegen) const;
    uint8_t area_id(uint8_t section) const;
    void enter(recomp::Context& context);
    void check_side_gate_hit(recomp::Context& context) const;
    void update_side_gate(Bus& bus, uint64_t frame) const;
    void prepare(Bus& bus, uint8_t section);
    void load_course_data(Bus& bus) const;
    void restore(Bus& bus);
    void read_progress(Bus& bus);
    void write_progress(Bus& bus) const;
    Mat4 photo_view(const TestCourseLayout& room, const Mat4& native_view, const Mat4& world) const;

    enum class StairView { none, left, far };
    struct PhotoCamera {
        uint64_t frame = 0;
        std::array<float, 3> previous_position{}, position{};
        Real3dSceneBuilder::TestRoom::Tree tree{};
        uint16_t previous_heading = 0;
        float heading = 0;
        int still_frames = 0, blend_frames = 0;
        StairView stairs = StairView::none;
        bool mirrored_stairs = false;
        bool house = false;
    } photo_;

    std::array<uint32_t, 4> area_entries_{};
    uint32_t native_grid_ = 0;
    uint32_t native_gate_flags_ = 0;
    uint8_t native_gate_mapping_ = 0;
    uint8_t section_ = 0;
    bool gate_ready_ = false;
    bool leaving_ = false;
    uint32_t saved_corridor_grid_ = 0;
    const TestCourseLayout* saved_corridor_layout_ = nullptr;
    bool enabled_ = false;
    bool report_ = true;
    bool linked_ = false;
};

} // namespace m3::games
