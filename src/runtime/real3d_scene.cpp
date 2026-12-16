#include "runtime/real3d_scene.hpp"

#ifdef SPIKEOUT_TEST_COURSE
#include "runtime/course_wall_textures.hpp"
#include "../../assets/custom-stage/christmas_meshes.hpp"
#include "../../assets/custom-stage/gingerbread_house_mesh.hpp"
#endif

#include "../../assets/christmas/santa_hat_meshes.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <span>
#include <unordered_map>

namespace m3 {

namespace {

// (the nodes' nesting, siblings not counted, as deep as Supermodel's attribute stack allows (Model.cpp StackLimit, 1024).
// 2026-11-10, issue #6: it was 64 with each sibling counted, and a long chain of siblings (the roadside guard rails
// after the rest of the road's objects) ended there: never visited)
constexpr int kMaxDepth = 1024;
constexpr uint32_t kMaxVisits = 200000;
constexpr uint32_t kMaxPolygonsPerModel = 65536;
constexpr int kScreenHeight = 384, kScreenWidth = 496;
constexpr uint32_t kSpikeHeads[] = {0x11c8a7, 0x2af376, 0x329ec8, 0x385329};
constexpr uint32_t kPassengerHead = 0x102b63;

// The words a culling node and a viewport are read from.
constexpr uint32_t kNodeWords = 10, kViewportWords = 0x26;

float as_float(uint32_t w) { return std::bit_cast<float>(w); }

// A node's sibling to walk, or 0 for none (a colour-table node has none).
uint32_t next_sibling(const uint32_t* node) {
    const uint32_t flags = node[0], sibling = node[8] & 0x1FFFFFF;
    const bool colour_table_node = (flags & 7) == 6, point_ref = flags & 0x10000000;
    return (!colour_table_node || point_ref) && !(sibling & 0x1000000) ? sibling : 0;
}

// The Real3D's 16-bit float (radii): a 6-bit exponent (above 31 it is
// negative: value - 64) over a 10-bit mantissa, no sign (the format
// Supermodel's R3DFloat::GetFloat16 describes).
float float16(uint32_t v) {
    const uint32_t e = (v >> 10) & 0x3F;
    const uint32_t biased = e <= 31 ? e + 127 : e + 127 - 64;
    return as_float(biased << 23 | (v & 0x3FF) << 13);
}

struct ModelVertex {
    float x = 0, y = 0, z = 0;    // model space
    float nx = 0, ny = 0, nz = 0; // normal (smooth shading)
    uint8_t shade = 0;            // the x word's low byte: a fixed shade (fixed shading)
    uint16_t u = 0, v = 0;        // texture coordinates as stored
};

// A polygon as read from a model: its header, its vertices (the shared ones taken from the polygon before), its
// address; and how many of them it read (n - shared: the vertices it has of its own).
struct ReadPolygon {
    uint32_t h[7];
    std::array<ModelVertex, 4> v;
    uint32_t addr;
    int n;
};

// A model's polygons read from the Real3D's memory, from its first to its last (the header's "last" bit), the end
// marker (word 6 zero) or kMaxPolygonsPerModel: what decode_model reads before it turns them by the model's matrix.
void read_model(const Real3d& mem, uint32_t addr, std::vector<ReadPolygon>& out) {
    out.clear();
    std::array<ModelVertex, 4> prev{};
    uint32_t a = addr;
    for (uint32_t count = 0; count < kMaxPolygonsPerModel; ++count) {
        ReadPolygon r;
        uint32_t* h = r.h;
        for (uint32_t i = 0; i < 7; ++i) h[i] = mem.model(a + i);
        if (h[6] == 0) break; // end of the model
        r.addr = a;
        const int n = (h[0] & 0x40) ? 4 : 3;
        std::array<ModelVertex, 4> v{};
        int j = 0;
        for (int i = 0; i < 4; ++i)
            if (h[0] & (1u << i)) v[static_cast<size_t>(j++)] = prev[static_cast<size_t>(i)];
        const int shared = j;
        uint32_t data = a + 7;
        for (; j < n; ++j, data += 4) {
            const uint32_t ix = mem.model(data), iy = mem.model(data + 1), iz = mem.model(data + 2), it = mem.model(data + 3);
            ModelVertex& w = v[static_cast<size_t>(j)];
            w.x = static_cast<float>(static_cast<int32_t>(ix) >> 8) / 2048.0f;
            w.y = static_cast<float>(static_cast<int32_t>(iy) >> 8) / 2048.0f;
            w.z = static_cast<float>(static_cast<int32_t>(iz) >> 8) / 2048.0f;
            // Signed bytes as the hardware reads them: (2b + 1) / 255 (Supermodel).
            auto byte_float = [](uint32_t b) { return (2.0f * static_cast<float>(static_cast<int8_t>(b & 0xFF)) + 1.0f) / 255.0f; };
            w.nx = byte_float(ix);
            w.ny = byte_float(iy);
            w.nz = byte_float(iz);
            w.shade = static_cast<uint8_t>(ix & 0xFF);
            w.u = static_cast<uint16_t>(it >> 16);
            w.v = static_cast<uint16_t>(it);
        }
        prev = v;
        r.v = v;
        r.n = n;
        out.push_back(r);
        a += 7 + static_cast<uint32_t>(n - shared) * 4;
        if (h[1] & 4) break; // its last polygon
    }
}

} // namespace

struct Real3dSceneBuilder::ModelCache {
    const Real3d* mem = nullptr; // (the memory the models were read from: another, all read again)
    std::unordered_map<uint32_t, std::vector<ReadPolygon>> models;
    std::vector<ReadPolygon> scratch; // (a model in polygon RAM, read each time)
};

Mat4 Mat4::identity() {
    Mat4 r;
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1;
    return r;
}

Mat4 Mat4::operator*(const Mat4& b) const {
    Mat4 r;
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += m[k * 4 + row] * b.m[c * 4 + k];
            r.m[c * 4 + row] = s;
        }
    return r;
}

Real3dScene::BackgroundFog Real3dScene::background_fog() const {
    BackgroundFog fog;
    float lowest = 1.0f;
    for (int priority = 0; priority < 4; ++priority) {
        bool any = false;
        for (size_t i = 0; i < viewports.size(); ++i) {
            const Viewport& v = viewports[i];
            if (v.priority != priority) continue;
            any = true;
            if (v.scroll_fog > 0 || (v.fog_density <= 0 && v.fog_start <= 0)) continue;
            if (v.fog_ambient < lowest) {
                fog.ambient = static_cast<int>(i);
                lowest = v.fog_ambient;
            }
        }
        if (fog.ambient >= 0 || any) break;
    }
    fog.ambient_alpha = 1.0f - lowest;

    for (int priority = 0; priority < 4 && fog.scroll < 0; ++priority)
        for (size_t i = 0; i < viewports.size(); ++i) {
            const Viewport& v = viewports[i];
            if (v.priority == priority && v.scroll_fog > 0 &&
                (fog.scroll < 0 || viewports[static_cast<size_t>(fog.scroll)].scroll_fog < v.scroll_fog))
                fog.scroll = static_cast<int>(i);
        }
    if (!fog_over_nothing && polygons.empty()) fog.scroll = -1; // (no 3D drawn: none; the header)
    if (fog.scroll < 0) return fog;
    const Viewport& scroll = viewports[static_cast<size_t>(fog.scroll)];
    for (size_t i = 0; i < viewports.size(); ++i) {
        const Viewport& v = viewports[i];
        if (v.fog_colour_set != scroll.fog_colour_set) continue;
        const bool spot_on_fog = v.spot_fog_colour[0] > 0 || v.spot_fog_colour[1] > 0 || v.spot_fog_colour[2] > 0;
        const bool has_fog = v.fog_density > 0 || v.fog_start > 0 || v.scroll_attenuation > 0;
        const bool spot_fog = v.fog_attenuation > 0 && spot_on_fog;
        if (!has_fog && !spot_fog) continue;
        // With regular fog on, the hardware seems to skip the spotlight on fog (Supermodel, ECA).
        fog.light = static_cast<int>(i);
        fog.attenuation = has_fog && spot_fog ? 0.0f : v.fog_attenuation;
        fog.spot = fog.attenuation > 0 && spot_on_fog;
        return fog;
    }
    fog.scroll = -1; // no viewport lights it
    return fog;
}

bool Real3dScene::quad_is_linear(const Vertex* e) {
    const float attr[4][6] = {{e[0].u, e[0].v, e[0].shade, e[0].nx, e[0].ny, e[0].nz},
                              {e[1].u, e[1].v, e[1].shade, e[1].nx, e[1].ny, e[1].nz},
                              {e[2].u, e[2].v, e[2].shade, e[2].nx, e[2].ny, e[2].nz},
                              {e[3].u, e[3].v, e[3].shade, e[3].nx, e[3].ny, e[3].nz}};
    const Vertex &p0q = e[0], &p1q = e[1], &p2q = e[2], &p3q = e[3];
    const float ax = p1q.x - p0q.x, ay = p1q.y - p0q.y, az = p1q.z - p0q.z;
    const float bx = p2q.x - p0q.x, by = p2q.y - p0q.y, bz = p2q.z - p0q.z;
    const float cx3 = p3q.x - p0q.x, cy3 = p3q.y - p0q.y, cz3 = p3q.z - p0q.z;
    // p3 = p0 + s a + t b (least squares), then the leftover off that plane.
    const float aa = ax * ax + ay * ay + az * az, ab = ax * bx + ay * by + az * bz, bb = bx * bx + by * by + bz * bz,
                ac = ax * cx3 + ay * cy3 + az * cz3, bc = bx * cx3 + by * cy3 + bz * cz3;
    const float det = aa * bb - ab * ab;
    if (det == 0) return false;
    const float s = (ac * bb - bc * ab) / det, t = (bc * aa - ac * ab) / det;
    const float rx = cx3 - s * ax - t * bx, ry = cy3 - s * ay - t * by, rz = cz3 - s * az - t * bz;
    const float extent = std::max({aa, bb, cx3 * cx3 + cy3 * cy3 + cz3 * cz3});
    bool linear = rx * rx + ry * ry + rz * rz <= extent * 1e-8f;
    for (size_t c = 0; c < 6 && linear; ++c) {
        const float predicted = attr[0][c] + s * (attr[1][c] - attr[0][c]) + t * (attr[2][c] - attr[0][c]);
        const float scale =
            std::max({std::abs(attr[0][c]), std::abs(attr[1][c]), std::abs(attr[2][c]), std::abs(attr[3][c]), 1.0f});
        linear = std::abs(predicted - attr[3][c]) <= scale * 1e-4f;
    }
    return linear;
}

float Real3dSceneBuilder::culling_float(uint32_t addr) const { return as_float(mem_->culling(addr)); }

void Real3dSceneBuilder::build(const Real3d& mem, Real3dScene& scene) {
    mem_ = &mem;
    scene_ = &scene;
    scene.viewports.clear();
    scene.polygons.clear();
    scene.vertices.clear();
    scene.viewport_info.clear();
    scene.models.clear();
    scene.stats = {};
    scene.block_culled = mem.block_culling();
    scene.fog_over_nothing = fog_over_nothing_;
    scene.game_camera = {};
    scene.game_camera_before = {};
    scene.placed.clear();
    scene.bodies.clear();
    scene.bodies_before.clear();
    scene.effects.clear();
    scene.effects_before.clear();
    models_.clear();
    viewport_models_.clear();
    visits_ = 0;
    model_number_ = Real3dScene::kNoModel;
#ifdef SPIKEOUT_TEST_COURSE
    scene.night_sky.reset();
#endif
    if (scene.block_culled) return; // no 3D: Supermodel clears to white, over the layers below
    walk_viewports(0x800000);
#ifdef SPIKEOUT_TEST_COURSE
    if (test_room_ && test_room_->photo_subject) place_photo_passenger();
    size_t room_viewport = scene.viewports.size();
    if (test_room_) {
        for (size_t i = 0; i < scene.viewports.size(); ++i) {
            const auto& viewport = scene.viewports[i];
            if (viewport.priority != 0 || viewport.width < 495 || viewport.height < 383) continue;
            if (room_viewport == scene.viewports.size()) room_viewport = i;
            if (viewport_models_[i].second == 0) continue;
            room_viewport = i;
            break;
        }
    }
#endif
    // The polygons, priority by priority.
    for (int priority = 0; priority < 4; ++priority)
        for (size_t v = 0; v < scene.viewports.size(); ++v)
            if (scene.viewports[v].priority == priority) {
#ifdef SPIKEOUT_TEST_COURSE
                if (v == room_viewport) draw_test_room(v);
#endif
                for (size_t i = 0; i < viewport_models_[v].second; ++i) {
                    const ModelRef& ref = models_[viewport_models_[v].first + i];
#ifdef SPIKEOUT_TEST_COURSE
                    if (test_room_) {
                        // The game still submits its 3D gate arrow in the test Area.
                        constexpr uint32_t gate_arrow_model = 0x5A510A;
                        // The first viewport draws the native backdrop. In the
                        // scene viewports replace the native terrain, scenery
                        // and course map while keeping the combat asset bank.
                        constexpr uint32_t scenery_bank = 0x660000;
                        // Player-held flamethrowers use an eight-frame sprite
                        // sequence separate from the enemy's fire sprite.
                        const bool combat_particle = ref.addr == 0x6DF843 ||
                            (ref.addr >= 0x661F55 && ref.addr < 0x66200D);
                        const bool native_map = ref.addr == 0x58C840 ||
                            (ref.addr >= 0x53D6D8 && ref.addr <= 0x53D917);
                        const bool native_scenery = ref.addr == 0x53A835 ||
                            (ref.addr >= scenery_bank && !combat_particle);
                        const bool replaced_model = v == 0 ? ref.addr >= 0x400000 :
                            priority == 0 && (native_map || native_scenery);
                        if (ref.addr == gate_arrow_model) {
                            // The arrow can cover the subjects in a photo.
                            if (!test_room_->gate_ready || test_room_->gate_open || test_room_->hide_gate_arrow) continue;
                        } else if (replaced_model) {
                            continue;
                        }
                    }
#endif
                    Real3dScene::Model model;
                    model.address = ref.addr;
                    model.path = ref.path;
                    model.viewport = static_cast<uint16_t>(v);
                    model.matrix = ref.matrix;
                    model.ancestors = ref.ancestors;
                    model.depth = ref.depth;
                    model.number = ref.number;
                    model.first_polygon = static_cast<uint32_t>(scene.polygons.size());
                    decode_model(v, ref);
                    if (santa_hats_) draw_santa_hat(model, ref.alpha);
                    model.polygon_count = static_cast<uint32_t>(scene.polygons.size()) - model.first_polygon;
                    scene.models.push_back(model);
                }
#ifdef SPIKEOUT_TEST_COURSE
                if (test_room_ && scene.viewports[v].priority == 3 &&
                    scene.viewport_info[v].addr == 0x800000)
                    draw_test_radar(v);
#endif
            }
}

#ifdef SPIKEOUT_TEST_COURSE
void Real3dSceneBuilder::draw_test_radar(size_t viewport) {
    const auto& vp = scene_->viewports[viewport];
    // Start changes the radar to a small viewport inside the yellow frame.
    // Its normal full-screen viewport carries the floating, unframed map.
    if (vp.width < 495 || vp.height < 383 || test_room_->radar_open) return;
    const auto& room = *test_room_;
    if (!(room.right > room.left && room.far > room.near)) return;
    constexpr float width = 116, height = 100;
    const float scale = std::min(width / (room.right - room.left), height / (room.far - room.near));
    const float map_w = (room.right - room.left) * scale, map_h = (room.far - room.near) * scale;
    const float x0 = 320 + (width - map_w) * 0.5f + hud_by_;
    const float y0 = 270 + (height - map_h) * 0.5f;
    const auto point = [&](float x, float z) {
        return std::pair{x0 + (x - room.left) * scale, y0 + (room.far - z) * scale};
    };
    const auto rect = [&](float x1, float y1, float x2, float y2,
                          std::array<float, 3> rgb, float alpha, float distance) {
        if (x2 <= x1 || y2 <= y1) return;
        const auto vertex = [&](float x, float y) {
            return Real3dScene::Vertex{(vp.left + (x - vp.x) / vp.width * (vp.right - vp.left)) * distance,
                                       (vp.top - (y - vp.y) / vp.height * (vp.top - vp.bottom)) * distance,
                                       -distance, 0, 0, 0, 0, 0, 0};
        };
        Real3dScene::Polygon polygon{};
        polygon.r = rgb[0]; polygon.g = rgb[1]; polygon.b = rgb[2];
        polygon.alpha = alpha;
        polygon.poly_alpha = alpha < 1;
        polygon.viewport = static_cast<uint16_t>(viewport);
        polygon.priority = vp.priority;
        polygon.vertex_count = 4;
        polygon.first_vertex = static_cast<uint32_t>(scene_->vertices.size());
        scene_->vertices.insert(scene_->vertices.end(),
                                 {vertex(x1, y2), vertex(x2, y2), vertex(x2, y1), vertex(x1, y1)});
        scene_->polygons.push_back(polygon);
    };
    const std::array<float, 3> floor{0.13f, 0.83f, 0.19f};
    const std::array<float, 3> wall{0.07f, 0.56f, 0.12f};
    rect(x0, y0, x0 + map_w, y0 + map_h, floor, 0.37f, 5.0f);
    if (room.corridor && room.platform.rise > 0) {
        const auto [edge, deck] = point(room.platform.left, room.platform.far);
        rect(edge, deck, x0 + map_w, y0 + map_h, wall, 0.52f, 4.9f);
        if (room.mirror_platform) {
            const auto [other, ignored] = point(room.left + room.right - room.platform.left, room.platform.far);
            (void)ignored;
            rect(x0, deck, other, y0 + map_h, wall, 0.52f, 4.9f);
        }
    }
    rect(x0, y0, x0 + map_w, y0 + 1.5f, wall, 0.66f, 4.8f);
    rect(x0, y0 + map_h - 1.5f, x0 + map_w, y0 + map_h, wall, 0.66f, 4.8f);
    rect(x0, y0, x0 + 1.5f, y0 + map_h, wall, 0.66f, 4.8f);
    rect(x0 + map_w - 1.5f, y0, x0 + map_w, y0 + map_h, wall, 0.66f, 4.8f);
    const auto [gate_l, gate_y] = point(room.gate_left, room.far);
    const auto [gate_r, unused] = point(room.gate_right, room.far);
    (void)unused;
    rect(gate_l, gate_y, gate_r, gate_y + 2, {1.0f, 0.78f, 0.18f}, 1.0f, 4.6f);
    for (const auto& mark : room.radar_markers) {
        const auto [x, y] = point(mark.x, mark.z);
        rect(x - 2, y - 2, x + 2, y + 2,
             mark.player ? std::array{0.12f, 0.43f, 1.0f} : std::array{1.0f, 0.12f, 0.10f},
             1.0f, 4.5f);
    }
}

void Real3dSceneBuilder::place_photo_passenger() {
    using Point = std::array<float, 3>;
    const auto& room = *test_room_;
    const auto& subject = *room.photo_subject;
    const auto& camera = room.view.m;
    auto to_world = [&](const ModelRef& ref) -> Point {
        const float x = ref.matrix.m[12] - camera[12], y = ref.matrix.m[13] - camera[13];
        const float z = ref.matrix.m[14] - camera[14];
        return {camera[0] * x + camera[1] * y + camera[2] * z, camera[4] * x + camera[5] * y + camera[6] * z,
                camera[8] * x + camera[9] * y + camera[10] * z};
    };
    const auto [sx, sy, sz] = subject.position;
    const auto viewport_refs = [&](size_t v) {
        const auto [begin, count] = viewport_models_[v];
        return std::span<ModelRef>(models_).subspan(begin, count);
    };
    bool spike_in_shot = false;
    const ModelRef* nearest = nullptr;
    size_t passenger_viewport = 0;
    float nearest_distance = 8.0f;
    for (size_t v = 0; v < viewport_models_.size(); ++v) {
        const auto& vp = scene_->viewports[v];
        if (vp.priority != 0 || vp.width < 495 || vp.height < 383) continue;
        for (const auto& ref : viewport_refs(v)) {
            if (std::ranges::find(kSpikeHeads, ref.addr) != std::end(kSpikeHeads)) {
                const auto [x, y, z] = to_world(ref);
                if (std::hypot(x - sx, z - sz) < 0.8f && std::abs(y - sy - 1.45f) < 0.8f) spike_in_shot = true;
            } else if (ref.addr == kPassengerHead && ref.depth >= 2) {
                const auto [x, y, z] = to_world(ref);
                const float distance = std::hypot(x - sx, z - sz);
                if (distance < nearest_distance) {
                    nearest = &ref;
                    passenger_viewport = v;
                    nearest_distance = distance;
                }
            }
        }
    }
    if (!spike_in_shot || !nearest) return;

    const uint32_t branch = nearest->ancestors[1];
    auto same_passenger = [&](const ModelRef& ref) {
        return ref.depth >= 2 && ref.ancestors[1] == branch && ref.addr >= 0x102000 && ref.addr < 0x108000;
    };
    Point torso = to_world(*nearest);
    float feet_y = torso[1];
    for (const auto& ref : viewport_refs(passenger_viewport)) {
        if (!same_passenger(ref)) continue;
        const auto position = to_world(ref);
        feet_y = std::min(feet_y, position[1]);
        if (ref.addr == 0x106e43) torso = position;
    }

    // Stage the companion on the camera side of Spike, with room for both
    // silhouettes. The simulation keeps its own attachment and animation.
    const float toward_camera = std::hypot(camera[2], camera[10]);
    if (toward_camera < 0.01f) return;
    float x = sx + 0.92f * camera[2] / toward_camera + 0.43f * camera[0];
    float z = sz + 0.92f * camera[10] / toward_camera + 0.43f * camera[8];
    if (sy > room.floor + 0.5f) {
        const bool mirrored = room.mirror_platform && sx < (room.left + room.right) * 0.5f;
        const float inner = mirrored ? room.left + room.right - room.platform.left : room.platform.left;
        x = std::clamp(x, (mirrored ? room.left : inner) + 0.3f, (mirrored ? inner : room.right) - 0.3f);
        z = std::clamp(z, room.near + 0.3f, room.platform.far - 0.3f);
    } else {
        x = std::clamp(x, room.left + 0.3f, room.right - 0.3f);
        z = std::clamp(z, room.near + 0.3f, room.far - 0.3f);
    }
    // The foot models' pivots are just above the soles.
    const Point delta{x - torso[0], sy - feet_y + 0.05f, z - torso[2]};
    Point eye_delta{};
    for (size_t axis = 0; axis < 3; ++axis)
        eye_delta[axis] = subject.weight * (camera[axis] * delta[0] + camera[axis + 4] * delta[1] + camera[axis + 8] * delta[2]);
    for (auto& ref : viewport_refs(passenger_viewport)) {
        if (!same_passenger(ref)) continue;
        for (size_t axis = 0; axis < 3; ++axis) ref.matrix.m[12 + axis] += eye_delta[axis];
    }
}

void Real3dSceneBuilder::draw_test_room(size_t viewport) {
    using Point = std::array<float, 3>;
    const auto& room = *test_room_;
    const auto& m = room.view.m;
    auto transform = [&](Point point) {
        const auto [x, y, z] = point;
        return Real3dScene::Vertex{m[0] * x + m[4] * y + m[8] * z + m[12],
                                   m[1] * x + m[5] * y + m[9] * z + m[13],
                                   m[2] * x + m[6] * y + m[10] * z + m[14], 0, 0, 0, 0, 0, 0};
    };
    Real3dScene::Model model;
    model.address = 0x00FFFF00;
    model.viewport = static_cast<uint16_t>(viewport);
    model.path = model.address;
    model.matrix = room.view;
    model.first_polygon = static_cast<uint32_t>(scene_->polygons.size());
    struct Surface {
        uint32_t x, y, width, height;
        float repeat_width, repeat_height;
        uint32_t page_y = 0;
        bool cutout = false;
    };
    // These tiles are present in the native texture set loaded by the course setup.
    constexpr Surface timber{896, 768, 128, 128, 3.8f, 3.8f};
    constexpr Surface cladding_tile{256, 512, 64, 128, 1.45f, 2.9f};
    namespace wall = course_wall_textures;
    constexpr Surface wallpaper{wall::kWallpaper, 0, wall::kTile, wall::kTile, 4.8f, 4.8f, wall::kFirstRow};
    constexpr float wreath_size = 1.38f;
    constexpr Surface wreath{wall::kWreath, 0, wall::kTile, wall::kTile, wreath_size, wreath_size, wall::kFirstRow, true};
    auto add_quad = [&](std::array<Real3dScene::Vertex, 4> vertices, Point rgb, bool two_sided,
                        const Surface* surface = nullptr) {
        const auto& p = vertices[0];
        const auto& q = vertices[1];
        const auto& r = vertices[2];
        const float ux = q.x - p.x, uy = q.y - p.y, uz = q.z - p.z;
        const float vx = r.x - p.x, vy = r.y - p.y, vz = r.z - p.z;
        const float facing = (uy * vz - uz * vy) * p.x + (uz * vx - ux * vz) * p.y + (ux * vy - uy * vx) * p.z;
        if (facing >= 0) {
            if (!two_sided) return;
            std::reverse(vertices.begin(), vertices.end());
        }
        Real3dScene::Polygon poly{};
        poly.r = rgb[0];
        poly.g = rgb[1];
        poly.b = rgb[2];
        poly.alpha = 1;
        if (surface) {
            poly.textured = true;
            poly.tx = surface->x;
            poly.ty = surface->y;
            poly.tw = surface->width;
            poly.th = surface->height;
            poly.page_y = surface->page_y;
            poly.contour = surface->cutout;
            if (surface->cutout) poly.wrap_u = poly.wrap_v = 1;
            poly.max_level = 4;
            // Keep the tile's seams visible at fighting distance.
            poly.lod_base = surface->page_y == wall::kFirstRow ? -8.4f : -5.0f;
        }
        poly.viewport = static_cast<uint16_t>(viewport);
        poly.priority = scene_->viewports[viewport].priority;
        poly.first_vertex = static_cast<uint32_t>(scene_->vertices.size());
        poly.vertex_count = 4;
        scene_->vertices.insert(scene_->vertices.end(), vertices.begin(), vertices.end());
        scene_->polygons.push_back(poly);
    };
    auto quad = [&](Point a, Point b, Point c, Point d, Point rgb, bool two_sided = false,
                    const Surface* surface = nullptr) {
        std::array vertices{transform(a), transform(b), transform(c), transform(d)};
        if (surface) {
            const float u = std::hypot(c[0] - b[0], c[1] - b[1], c[2] - b[2]) *
                static_cast<float>(surface->width) / surface->repeat_width;
            const float v = std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]) *
                static_cast<float>(surface->height) / surface->repeat_height;
            vertices[2].u = vertices[3].u = u;
            vertices[1].v = vertices[2].v = v;
            if (surface->cutout) {
                vertices[0].v = vertices[3].v = v;
                vertices[1].v = vertices[2].v = 0;
            } else if (surface->page_y == wall::kFirstRow) {
                const float length = std::hypot(c[0] - b[0], c[2] - b[2]);
                const float start_u = ((c[0] - b[0]) * a[0] + (c[2] - b[2]) * a[2]) / length *
                    static_cast<float>(surface->width) / surface->repeat_width;
                for (auto& vertex : vertices) vertex.u += start_u;
                const float start_v = a[1] * static_cast<float>(surface->height) / surface->repeat_height;
                for (auto& vertex : vertices) vertex.v = -start_v - vertex.v;
            }
        }
        add_quad(vertices, rgb, two_sided, surface);
    };

    // The stock stage fills the screen in these shots. Give the authored
    // scene its own backdrop even when the camera clips the room out.
    const auto& vp = scene_->viewports[viewport];
    if (room.corridor) {
        Real3dScene::NightSky sky{viewport, {}, {}, {}};
        // Transpose the view rotation to go from eye-space rays to world space.
        for (size_t axis = 0; axis < 3; ++axis) {
            const size_t col = 4 * axis;
            sky.origin[axis] = m[col] * vp.left + m[col + 1] * vp.top - m[col + 2];
            sky.across[axis] = m[col] * (vp.right - vp.left);
            sky.down[axis] = m[col + 1] * (vp.bottom - vp.top);
        }
        scene_->night_sky = sky;
    } else {
        constexpr float depth = 250.0f;
        auto corner = [](float x, float y) {
            return Real3dScene::Vertex{x * depth, y * depth, -depth, 0, 0, 0, 0, 0, 0};
        };
        add_quad({corner(vp.left, vp.bottom), corner(vp.right, vp.bottom),
                  corner(vp.right, vp.top), corner(vp.left, vp.top)},
                 {0.10f, 0.13f, 0.16f}, true);
    }

    const auto [left, near, right, far, y, gate_left, gate_right, view, corridor, gate_ready, gate_open,
                photo_transform, platform, decor, mirror_platform, hide_gate_arrow, radar_open, photo_subject, radar_markers] = room;
    (void)radar_markers;
    (void)radar_open;
    const float top = y + 5.0f;
    // Cap all four stretches at the terrace height. The collision grid
    // still has full-height perimeter walls and owns the operable gate.
    const float wall_top = corridor && platform.rise > 0 ? y + platform.rise : top;
    const Point floor{0.83f, 0.88f, 0.90f};
    const Point side{0.78f, 0.88f, 0.91f};
    const Point end{0.70f, 0.77f, 0.81f};
    auto wall_panel = [&](Point a, Point b, Point c, Point d, Point rgb) {
        const float trim = y + 0.95f;
        Point top_a = a, top_d = d;
        top_a[1] = top_d[1] = trim;
        quad(a, top_a, top_d, d, {0.48f, 0.42f, 0.39f}, false, &cladding_tile);
        quad(top_a, b, c, top_d, rgb, false, &wallpaper);
    };
    quad({left, y, near}, {left, y, far}, {right, y, far}, {right, y, near}, floor, false, &timber);
    wall_panel({left, y, near}, {left, wall_top, near}, {left, wall_top, far}, {left, y, far}, side);
    wall_panel({right, y, far}, {right, wall_top, far}, {right, wall_top, near}, {right, y, near}, side);
    wall_panel({right, y, near}, {right, wall_top, near}, {left, wall_top, near}, {left, y, near}, end);
    wall_panel({left, y, far}, {left, wall_top, far}, {gate_left, wall_top, far}, {gate_left, y, far}, end);
    wall_panel({gate_right, y, far}, {gate_right, wall_top, far}, {right, wall_top, far}, {right, y, far}, end);
    auto draw_prop = [&](const TestRoom::Tree& placement, std::span<const course_decor::Vertex> vertices,
                         std::span<const course_decor::Face> faces, float bounds) {
        const float ground = y + placement.elevation;
        const float radius = bounds * placement.scale;
        const auto centre = transform({placement.x, ground, placement.z});
        const float depth = -centre.z;
        if (depth < -radius ||
            centre.x < vp.left * depth - radius * std::hypot(1.0f, vp.left) ||
            centre.x > vp.right * depth + radius * std::hypot(1.0f, vp.right) ||
            centre.y < vp.bottom * depth - radius * std::hypot(1.0f, vp.bottom) ||
            centre.y > vp.top * depth + radius * std::hypot(1.0f, vp.top)) return;
        std::vector<Real3dScene::Vertex> prop;
        prop.reserve(vertices.size());
        const float unit = 0.001f * placement.scale;
        for (const auto& vertex : vertices) {
            prop.push_back(transform({placement.x + vertex.x * unit, ground + vertex.y * unit,
                                      placement.z + vertex.z * unit}));
        }
        Real3dScene::Polygon polygon{};
        polygon.alpha = 1.0f;
        polygon.viewport = static_cast<uint16_t>(viewport);
        polygon.priority = scene_->viewports[viewport].priority;
        for (const auto& face : faces) {
            const auto& a = prop[face.a];
            const auto& b = prop[face.b];
            const auto& c = prop[face.c];
            const float ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z;
            const float vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
            if ((uy * vz - uz * vy) * a.x + (uz * vx - ux * vz) * a.y + (ux * vy - uy * vx) * a.z >= 0)
                continue;
            polygon.r = static_cast<float>((face.rgb >> 16) & 255) / 255.0f;
            polygon.g = static_cast<float>((face.rgb >> 8) & 255) / 255.0f;
            polygon.b = static_cast<float>(face.rgb & 255) / 255.0f;
            polygon.first_vertex = static_cast<uint32_t>(scene_->vertices.size());
            scene_->vertices.insert(scene_->vertices.end(), {a, b, c});
            scene_->polygons.push_back(polygon);
        }
    };
    if (corridor) {
        const auto [large_tree, corner_tree] = decor.trees(left, near, right, far);
        auto draw_tree = [&](const TestRoom::Tree& tree) {
            draw_prop(tree, course_decor::tree_vertices, course_decor::tree_faces, 7.0f);
        };
        draw_tree(large_tree);
        if (decor.house_z != 0) {
            if (!mirror_platform) draw_tree(corner_tree);
            draw_prop({(left + right) * 0.5f, decor.house_z, 1.0f},
                      course_decor::gingerbread_house_vertices, course_decor::gingerbread_house_faces, 6.5f);
        } else {
            draw_tree(corner_tree);
        }
        auto draw_platform = [&](bool mirrored) {
            const auto [edge, deck_end, stair_run, rise] = platform;
            const Point boards{0.71f, 0.55f, 0.39f}, fascia{0.47f, 0.37f, 0.29f};
            constexpr float tread = TestRoom::Platform::tread;
            const int steps = static_cast<int>(stair_run / tread);
            const float riser = rise / static_cast<float>(steps + 1);
            const auto world_x = [&](float x) { return mirrored ? left + right - x : x; };
            auto deck_surface = [&](float x0, float z0, float x1, float z1, float height) {
                const float a = world_x(mirrored ? x1 : x0);
                const float b = world_x(mirrored ? x0 : x1);
                quad({a, height, z0}, {a, height, z1}, {b, height, z1}, {b, height, z0},
                     boards, false, &timber);
            };
            deck_surface(edge, near, right, deck_end, y + rise);
            for (int tier = 0; tier <= steps; ++tier) {
                const float offset = static_cast<float>(tier) * tread;
                const float x = edge - offset, z = deck_end + offset;
                const float height = y + rise - static_cast<float>(tier) * riser;
                if (tier > 0) {
                    deck_surface(x, near, x + tread, z, height);
                    deck_surface(x + tread, z - tread, right, z, height);
                }
                const float below = tier == steps ? y : height - riser;
                const float a = world_x(x), wall = world_x(right);
                quad({a, below, near}, {a, height, near}, {a, height, z}, {a, below, z}, fascia, true, &timber);
                quad({a, below, z}, {a, height, z}, {wall, height, z}, {wall, below, z}, fascia, true, &timber);
            }
        };
        if (platform.rise > 0) {
            draw_platform(false);
            draw_tree(platform.tree(right, near));
            if (mirror_platform) {
                draw_platform(true);
                draw_tree(platform.tree(left, near, true));
            }
        }
    } else {
        for (float z = near + 2.0f; z < far - 1.0f; z += 3.0f) {
            const float centre = (left + right) / 2;
            quad({centre - 0.06f, y + 0.015f, z}, {centre - 0.06f, y + 0.015f, z + 0.9f},
                 {centre + 0.06f, y + 0.015f, z + 0.9f}, {centre + 0.06f, y + 0.015f, z},
                 {0.62f, 0.59f, 0.44f});
        }
    }

    // The posts and lintel stay in place after the barred panel opens.
    auto box = [&](Point lo, Point hi, Point color) {
        const auto [x0, y0, z0] = lo;
        const auto [x1, y1, z1] = hi;
        const Point edge{color[0] * 0.62f, color[1] * 0.62f, color[2] * 0.62f};
        const Point cap{std::min(color[0] * 1.2f, 1.0f), std::min(color[1] * 1.2f, 1.0f),
                        std::min(color[2] * 1.2f, 1.0f)};
        quad({x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0}, color);
        quad({x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}, {x0, y0, z1}, color);
        quad({x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}, {x0, y0, z0}, edge);
        quad({x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}, {x1, y0, z1}, edge);
        quad({x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, cap);
        quad({x0, y0, z1}, {x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, edge);
    };
    const Point frame{0.42f, 0.48f, 0.51f};
    constexpr float post = 0.28f;
    const float head = top - 0.42f;
    box({gate_left - post, y, far - 0.38f}, {gate_left, top, far + 0.20f}, frame);
    box({gate_right, y, far - 0.38f}, {gate_right + post, top, far + 0.20f}, frame);
    box({gate_left, head, far - 0.32f}, {gate_right, top, far + 0.18f}, frame);
    const Point beacon = gate_open ? Point{0.19f, 0.76f, 0.43f} :
        gate_ready ? Point{1.0f, 0.69f, 0.18f} : Point{0.36f, 0.17f, 0.08f};
    const float centre = (gate_left + gate_right) * 0.5f;
    if (corridor) {
        const float half = wreath_size * 0.5f, bottom = top - 0.21f - half, z = far - 0.36f;
        // Keep the readiness light readable under the wreath.
        box({centre - 0.28f, head + 0.09f, far - 0.40f}, {centre + 0.28f, top - 0.09f, far - 0.37f}, beacon);
        quad({centre - half, bottom, z}, {centre - half, bottom + wreath_size, z},
             {centre + half, bottom + wreath_size, z}, {centre + half, bottom, z}, {1, 1, 1}, true, &wreath);
    } else {
        box({centre - 0.42f, head + 0.09f, far - 0.38f},
            {centre + 0.42f, top - 0.09f, far - 0.31f}, beacon);
    }
    if (!gate_open) {
        const Point rails = gate_ready ? Point{0.79f, 0.51f, 0.19f} : Point{0.51f, 0.37f, 0.24f};
        for (float x = gate_left + 0.12f; x < gate_right - 0.14f; x += 0.42f)
            box({x, y, far - 0.14f}, {x + 0.14f, head, far + 0.08f}, rails);
        for (float h : {0.38f, 2.15f, 3.85f})
            box({gate_left, y + h, far - 0.23f}, {gate_right, y + h + 0.20f, far - 0.06f}, rails);
    }
    model.polygon_count = static_cast<uint32_t>(scene_->polygons.size()) - model.first_polygon;
    if (model.polygon_count) scene_->models.push_back(model);
}
#endif

void Real3dSceneBuilder::draw_santa_hat(const Real3dScene::Model& head, float alpha, bool preview) {
    using namespace santa_hats;
    struct Fit {
        uint32_t head_address;
        std::span<const Point> vertices;
        std::span<const Face> faces;
        float width, depth, height;
        float x, y, z;
    };
    // The four fighter heads keep their model addresses between fighter select and gameplay.
    // Spike's passenger has a separate head transform.
    constexpr uint32_t kMikhailHead = 0x31f139, kMikhailHeadLow = 0x323080;
    static constexpr Fit fits[] = {
        {0x11c8a7, kPavelVertices, kPavelFaces, .233f, .213f, .252f, .003f, .0f, .102f}, // Spike
        {0x102b63, kPavelVertices, kPavelFaces, .183f, .163f, .187f, .0f, .002f, .112f}, // Spike's passenger
        {0x169925, kDormanVertices, kDormanFaces, .225f, .212f, .240f, .004f, .0f, .122f}, // Linda
        {0x16de14, kDormanVertices, kDormanFaces, .230f, .216f, .242f, .001f, .0f, .116f}, // Tenshin
        {0x172823, kPavelVertices, kPavelFaces, .237f, .215f, .255f, .003f, .0f, .120f}, // White
        {kMikhailHead, kPavelVertices, kPavelFaces, .238f, .239f, .235f, -.024f, .0f, .126f},
        {kMikhailHeadLow, kPavelVertices, kPavelFaces, .238f, .239f, .235f, -.024f, .0f, .126f},
    };
    const auto fit = std::ranges::find(fits, head.address, &Fit::head_address);
    if (fit == std::end(fits) || alpha <= 0) return;
    if ((head.address == kMikhailHead || head.address == kMikhailHeadLow) && !preview) {
        // The final boss shares this head. The playable fighter uses the hair tile in a player-seat atlas.
        constexpr uint32_t kTextureLocation = 0x100fbfu; // upload header: X bits 0-5, Y bits 7-11, page bit 20
        const auto polygons = std::span(scene_->polygons).subspan(head.first_polygon);
        const bool player_hair = std::ranges::any_of(polygons, [&](const auto& p) {
            if (!p.textured) return false;
            const uint32_t location = p.tx / 32 | ((p.ty / 32) << 7) | ((p.page_y / 1024) << 20);
            return std::ranges::any_of(mikhail_atlases_, [&](uint32_t atlas) {
                return atlas != 0 && (atlas & kTextureLocation) == location;
            });
        });
        if (!player_hair) return;
    }

    // Keep the hat in the head's polygon range so motion interpolation uses exactly the same transform.
    const auto& m = head.matrix.m;
    constexpr size_t vertex_capacity = std::max(std::size(kPavelVertices), std::size(kDormanVertices));
    std::array<Real3dScene::Vertex, vertex_capacity> vertices;
    for (size_t i = 0; i < fit->vertices.size(); ++i) {
        const Point& point = fit->vertices[i];
        const float x = fit->x + point.x * (fit->width / 10000);
        const float y = fit->y + point.y * (fit->depth / 10000);
        const float z = fit->z + point.z * (fit->height / 10000);
        vertices[i] = {m[0] * x + m[4] * y + m[8] * z + m[12],
                       m[1] * x + m[5] * y + m[9] * z + m[13],
                       m[2] * x + m[6] * y + m[10] * z + m[14], 0, 0, 0, 0, 0, 0};
    }

    Real3dScene::Polygon polygon{};
    polygon.alpha = alpha;
    polygon.poly_alpha = alpha < 1.0f;
    polygon.lit = true;
    polygon.fog = 1.0f;
    polygon.viewport = head.viewport;
    polygon.priority = scene_->viewports[head.viewport].priority;
    for (const Face& face : fit->faces) {
        const auto& a = vertices[face.a];
        const auto& b = vertices[face.b];
        const auto& c = vertices[face.c];
        const float ux = b.x - a.x, uy = b.y - a.y, uz = b.z - a.z;
        const float vx = c.x - a.x, vy = c.y - a.y, vz = c.z - a.z;
        const float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        if (nx * a.x + ny * a.y + nz * a.z >= 0) continue;
        const float length = std::hypot(nx, ny, nz);
        polygon.r = static_cast<float>(face.rgb >> 16) / 255;
        polygon.g = static_cast<float>((face.rgb >> 8) & 255) / 255;
        polygon.b = static_cast<float>(face.rgb & 255) / 255;
        polygon.first_vertex = static_cast<uint32_t>(scene_->vertices.size());
        for (const auto* vertex : {&a, &b, &c})
            scene_->vertices.push_back({vertex->x, vertex->y, vertex->z, 0, 0, 0, nx / length, ny / length, nz / length});
        scene_->polygons.push_back(polygon);
    }
}

// ---- Viewports and nodes ----

void Real3dSceneBuilder::walk_viewports(uint32_t addr) {
    for (int n = 0; n < 256 && (addr & 0xFFFFFF) != 0; ++n) {
        const uint32_t* node = mem_->culling_ptr(addr, kViewportWords);
        if (!node) return;
        Real3dScene::Viewport vp;
        vp.priority = static_cast<int>((node[0] >> 3) & 3);
        // Position 12.4 and size 14.2 (as Supermodel's GL viewport): its
        // bottom edge is placed from the bottom of the screen. The width is
        // the pixels whose centres are inside the game's: a whole screen's is
        // 495.75 (all 496 pixels: the last one's centre at 495.5), drawn at
        // its scale, the frustum's right side carried out to them (below).
        // Rounded down to 495 the screen's last column was never drawn (the
        // layer below showing through: a line at the right edge, 4 window
        // pixels at render scale 4); Supermodel scales 495.75 to the window
        // before it rounds, losing less than a window pixel.
        float game_width = 0;
        {
            const float x = static_cast<float>(node[0x1A] & 0xFFFF) / 16.0f, y = static_cast<float>(node[0x1A] >> 16) / 16.0f;
            const float w = static_cast<float>(node[0x14] & 0xFFFF) / 4.0f, h = static_cast<float>(node[0x14] >> 16) / 4.0f;
            const int bottom = static_cast<int>(static_cast<float>(kScreenHeight) - (y + h)), height = static_cast<int>(h);
            vp.x = static_cast<float>(static_cast<int>(x));
            vp.width = std::floor(w + 0.5f);
            game_width = w;
            vp.height = static_cast<float>(height);
            vp.y = static_cast<float>(kScreenHeight - (bottom + height));
        }
        const float cv = as_float(node[0x8]), cw = as_float(node[0x9]);
        const float io = as_float(node[0xA]), jo = as_float(node[0xB]);
        vp.cota = as_float(node[0x3]);
        vp.left = -jo / cv;
        vp.right = (1.0f - jo) / cv;
        if (game_width > 0 && vp.width != game_width) vp.right = vp.left + (vp.right - vp.left) * (vp.width / game_width);
        vp.bottom = -(1.0f - io) / cw;
        vp.top = io / cw;
        // The sun as GL axes see it (x, y, z = word 5, -6, -4).
        vp.sun = {as_float(node[0x05]), -as_float(node[0x06]), -as_float(node[0x04])};
        vp.sun_intensity = std::clamp(as_float(node[0x07]), 0.0f, 1.0f);
        if (!(vp.sun_intensity == vp.sun_intensity)) vp.sun_intensity = 0; // NaN
        vp.ambient = static_cast<float>((node[0x24] >> 8) & 0xFF) / 255.0f;
        // Fog: 0x22 colour (RGB888), 0x23 density (float), 0x25 start (low
        // half, signed, / 255) and fog ambient (bits 16-23, / 255).
        const float fog_ambient = static_cast<float>((node[0x25] >> 16) & 0xFF) / 255.0f;
        vp.fog_ambient = fog_ambient;
        vp.scroll_fog = static_cast<float>(node[0x20] & 0xFF) / 255.0f;
        vp.scroll_attenuation = static_cast<float>(node[0x24] & 0xFF) / 255.0f;
        vp.fog_colour = {static_cast<float>((node[0x22] >> 16) & 0xFF) / 255.0f * fog_ambient,
                         static_cast<float>((node[0x22] >> 8) & 0xFF) / 255.0f * fog_ambient,
                         static_cast<float>(node[0x22] & 0xFF) / 255.0f * fog_ambient};
        vp.fog_density = std::abs(as_float(node[0x23]));
        if (!(vp.fog_density < 99999.0f)) vp.fog_density = 0; // NaN or huge: none
        vp.fog_start = static_cast<float>(static_cast<int16_t>(node[0x25] & 0xFFFF)) / 255.0f;
        vp.fog_colour_set = {static_cast<float>((node[0x22] >> 16) & 0xFF) / 255.0f,
                             static_cast<float>((node[0x22] >> 8) & 0xFF) / 255.0f,
                             static_cast<float>(node[0x22] & 0xFF) / 255.0f};
        vp.fog_attenuation = static_cast<float>((node[0x24] >> 16) & 0xFF) / 255.0f;
        // Spotlight (Supermodel's reading): 0x1E / 0x1D the centre x / y
        // (13.3, screen pixels) in the low halves and sizes in the high ones
        // (radius 2047 / size); 0x21 1 / start distance, 0x1F extent; 0x20
        // colour indices, RGB one bit each: the light (bits 11-13) and on fog
        // (bits 8-10).
        static constexpr std::array<std::array<float, 3>, 8> kSpotColours{{
            {0, 0, 0}, {0, 0, 1}, {0, 1, 0}, {0, 1, 1}, {1, 0, 0}, {1, 0, 1}, {1, 1, 0}, {1, 1, 1}}};
        vp.spot_x = static_cast<float>(static_cast<int16_t>(node[0x1E] & 0xFFFF)) / 8.0f;
        vp.spot_y = static_cast<float>(static_cast<int16_t>(node[0x1D] & 0xFFFF)) / 8.0f;
        vp.spot_rx = std::round(2047.0f / std::max(1.0f, static_cast<float>(node[0x1E] >> 16)));
        vp.spot_ry = std::round(2047.0f / std::max(1.0f, static_cast<float>(node[0x1D] >> 16)));
        vp.spot_start = 1.0f / as_float(node[0x21]);
        vp.spot_extent = as_float(node[0x1F]);
        vp.spot = vp.spot_start == vp.spot_start && std::abs(vp.spot_start) < 1e30f; // not NaN or infinite
        if (!(vp.spot_extent == vp.spot_extent)) vp.spot_extent = 0;
        vp.spot_colour = kSpotColours[(node[0x20] >> 11) & 7];
        vp.spot_fog_colour = kSpotColours[(node[0x20] >> 8) & 7];
        auto black = [](const std::array<float, 3>& c) { return c[0] == 0 && c[1] == 0 && c[2] == 0; };
        if (black(vp.spot_colour) && black(vp.spot_fog_colour)) vp.spot = false; // both colours off: nothing to light
        if (vp.spot && vp.spot_extent != 0) ++scene_->stats.spotlights;
        matrix_base_ = node[0x16] & 0xFFFFFF;
        lod_table_ = node[0x17] & 0xFFFFFF;
        for (uint32_t i = 0; i < 8; ++i) planes_[i] = as_float(node[0x0C + i]);
        // Widescreen (set_extend): a viewport over the whole screen opened
        // out to the sides, as Supermodel's CNew3D::CalcViewport: over the
        // whole wide picture (its viewport is the window's), the side planes'
        // x terms scaled by the width's ratio. The sides go on at the game's
        // scale from its left edge to the wide picture's right one, so the
        // middle is drawn as the arcade's.
        if (extend_ > 0 && vp.x == 0 && vp.width >= 495 && vp.y == 0 && vp.height >= 383) {
            const float e = static_cast<float>(extend_), total = static_cast<float>(kScreenWidth) + 2.0f * e;
            const float per = (vp.right - vp.left) / vp.width; // the frustum's width a pixel
            vp.left -= per * e;
            vp.right = vp.left + per * total;
            const float widen = total / vp.width; // (culling a little wider than the picture: kept safe)
            planes_[1] /= widen;
            planes_[5] /= widen;
            vp.x = -e;
            vp.width = total;
        } else if (extend_ > 0 && vp.y == 0 && vp.height >= 383 && vp.width >= 1 && (vp.x == 0 || vp.x + vp.width >= 495)) {
            // A viewport the screen's height reaching one side only (the staff
            // credits' sunset, the left 288 pixels by the names): opened out
            // past that side alone, at the game's scale, so that the rest of
            // the screen (the names' black) stays as it was.
            const float e = static_cast<float>(extend_);
            const float per = (vp.right - vp.left) / vp.width;
            const float widen = (vp.width + e) / vp.width; // (culling: kept safe, as above)
            if (vp.x == 0) {
                vp.left -= per * e;
                vp.x = -e;
            } else {
                vp.right += per * e;
            }
            vp.width += e;
            planes_[1] /= widen;
            planes_[5] /= widen;
        }
        // Widescreen HUD (set_hud_viewport): the game's HUD viewport, its picture `hud_by_` pixels right. Over the
        // whole screen (the radar as usual, opened out above): the picture moved inside it. A box of its own (the
        // radar zoomed in its frame, Start in play; issue 49): the box moved, or the picture would be cut off at
        // the box's old place.
        if (hud_by_ > 0 && addr == hud_viewport_ && vp.priority == hud_priority_ && vp.width > 0) {
            const float by = static_cast<float>(hud_by_);
            if (vp.x <= 0 && vp.x + vp.width >= static_cast<float>(kScreenWidth) - 1.0f) {
                const float per = (vp.right - vp.left) / vp.width;
                vp.left -= per * by;
                vp.right -= per * by;
            } else {
                vp.x += by;
                vp.spot_x += by;
            }
        }
        const size_t first_model = models_.size();
        attribs_ = {};

        // The eye: games store X, Y, Z but the Real3D takes Z, X, Y with
        // Y and Z flipped; this turns that back into GL axes.
        matrix_ = Mat4{};
        matrix_.m = {0, 0, -1, 0, 1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 0, 1};
        const uint32_t eye = node[0x15] & 0xFFF;
        if (eye == 0) {
            multiply_matrix(0);
#ifdef SPIKEOUT_TEST_COURSE
            if (test_room_ && test_room_->photo_transform && vp.priority == 0 &&
                vp.width >= 495 && vp.height >= 383) {
                // Change the main camera before walking the models, so visibility
                // and level of detail are computed from the same eye as the room.
                const Mat4& change = *test_room_->photo_transform;
                matrix_ = change * matrix_;
                // The passenger may start outside the tight composition.
                // Keep a margin when collecting photos' actor meshes.
                if (test_room_->photo_subject) {
                    planes_[1] *= 0.35f;
                    planes_[3] *= 0.35f;
                    planes_[5] *= 0.35f;
                    planes_[7] *= 0.35f;
                }
                const auto sun = vp.sun;
                for (int row = 0; row < 3; ++row)
                    vp.sun[row] = change.m[row] * sun[0] + change.m[4 + row] * sun[1] + change.m[8 + row] * sun[2];
            }
#endif
            coord_sys_ = matrix_;
        } else {
            coord_sys_ = matrix_;
            multiply_inverse_matrix(eye);
        }
        coord_sys_.m[12] = coord_sys_.m[13] = coord_sys_.m[14] = 0;
        coord_sys_.m[15] = 1;

        // Smooth motion: the first node's matrix, the viewport's camera (read
        // only: the walk below takes it again as it goes).
        if (const uint32_t first = node[0x02]; (first & 0xFFFFFF) != 0 && ((first >> 24) & 5) == 0)
            if (const uint32_t* top = mem_->culling_ptr(first & 0xFFFFFF); top && (top[0] & 3) != 0 && !(top[0] & 0x10))
                if (const uint32_t index = top[3] & 0xFFF; index != 0) {
                    const Mat4 saved = matrix_;
                    multiply_matrix(index);
                    vp.camera = matrix_;
                    matrix_ = saved;
                    vp.camera_index = static_cast<int>(index);
                    for (uint32_t i = 0; i < 12; ++i) vp.camera_words[i] = mem_->culling(matrix_base_ + index * 12 + i);
                }

        path_ = (2166136261u ^ addr) * 16777619u; // each viewport's tree its own
        ancestors_.assign(1, path_);
        if (!(node[0] & 0x20) && vp.width > 0 && vp.height > 0 && cv != 0 && cw != 0) walk_pointer(node[0x02], 0);
        const size_t model_count = models_.size() - first_model;
        scene_->viewports.push_back(vp);
        viewport_models_.emplace_back(first_model, model_count);
        scene_->viewport_info.push_back({vp.priority, vp.x, vp.y, vp.width, vp.height, addr, eye,
                                         static_cast<uint32_t>(model_count), (node[0] & 0x20) != 0,
                                         {node[0x1D], node[0x1E], node[0x1F], node[0x20], node[0x21]}});
        ++scene_->stats.viewports;
        if (node[0x01] == 0x01000000) return;
        addr = node[0x01];
    }
}

void Real3dSceneBuilder::walk_pointer(uint32_t ptr, int depth) {
    if ((ptr & 0xFFFFFF) == 0) return;
    switch ((ptr >> 24) & 5) {
    case 0: walk_node(ptr & 0xFFFFFF, depth); break;
    case 1: add_model(ptr & 0xFFFFFF); break;
    case 4: { // a list of culling nodes
        const uint32_t* list = mem_->culling_ptr(ptr & 0xFFFFFF);
        for (int i = 0; list && i < 4096; ++i) {
            const uint32_t e = mem_->culling((ptr & 0xFFFFFF) + static_cast<uint32_t>(i));
            if (!(e & 0x01000000)) walk_node(e & 0xFFFFFF, depth + 1);
            if (e & 0x02000000) break;
        }
        break;
    }
    default: break;
    }
}

// Siblings first, as Supermodel does: a chain's last node is drawn first. The chain is listed, not walked by
// recursion, so a long or looping one can't use up the stack (a sibling: no deeper).
void Real3dSceneBuilder::walk_node(uint32_t addr, int depth) {
    const size_t chain_start = sibling_chain_.size();
    for (const uint32_t* node = enter_node(addr, depth); node;) {
        sibling_chain_.push_back(addr);
        addr = next_sibling(node);
        node = addr ? enter_node(addr, depth) : nullptr;
    }
    while (sibling_chain_.size() > chain_start) {
        const uint32_t at = sibling_chain_.back();
        sibling_chain_.pop_back();
        draw_node(at, mem_->culling_ptr(at, kNodeWords), depth);
    }
}

// The node at `addr` if it is drawn from here (counted), else nullptr.
const uint32_t* Real3dSceneBuilder::enter_node(uint32_t addr, int depth) {
    if (depth > kMaxDepth || ++visits_ > kMaxVisits) return nullptr;
    const uint32_t* node = mem_->culling_ptr(addr, kNodeWords);
    if (!node) return nullptr;
    const uint32_t flags = node[0];
    if ((flags & 3) == 0) return nullptr; // a viewport, not drawn from here
    if ((flags & 0x300) == 0x300) {       // hidden
        ++scene_->stats.hidden_nodes;
        return nullptr;
    }
    ++scene_->stats.nodes;
    return node;
}

void Real3dSceneBuilder::draw_node(uint32_t addr, const uint32_t* node, int depth) {
    const uint32_t flags = node[0];
    const uint32_t child = node[7] & 0x7FFFFFF;

    if (flags & 4) // the colour table address, in pieces
        colour_table_ = ((node[3] >> 19) | ((node[7] >> 28) << 13) | ((node[8] >> 25) << 17)) & 0xFFFFF;

    const Attribs saved_attribs = attribs_;
    const Mat4 saved_matrix = matrix_;
    const uint32_t saved_path = path_;
    const uint32_t saved_number = model_number_;
    if (model_nodes_)
        if (const auto it = model_nodes_->find(addr & 0xFFFFFF); it != model_nodes_->end()) model_number_ = it->second;
    path_ = (path_ ^ addr) * 16777619u;
    ancestors_.push_back(path_);
    if (node[2] & 0x8000) {
        attribs_.tex_x = 32 * static_cast<int>((node[2] >> 7) & 0x3F);
        attribs_.tex_y = 32 * static_cast<int>(node[2] & 0x1F);
        attribs_.page = static_cast<int>((node[2] >> 14) & 1);
    }
    if (node[1] & 1) attribs_.model_scale = as_float(node[1] & ~3u);
    if (node[1] & 2) attribs_.no_culling = true;
    if (flags & 0x10) { // translation only
        Mat4 t = Mat4::identity();
        t.m[12] = as_float(node[4]);
        t.m[13] = as_float(node[5]);
        t.m[14] = as_float(node[6]);
        matrix_ = matrix_ * t;
    } else if (node[3] & 0xFFF) {
        multiply_matrix(node[3] & 0xFFF);
    }
    if (flags & 0x80) reset_rotation();

    // Frustum: the node's bounding sphere (cull radius) against the
    // viewport's four planes; its position is the matrix's translation.
    const float x = matrix_.m[12], y = matrix_.m[13], z = matrix_.m[14];
    const float cull_radius = float16(node[9] & 0xFFFF) * attribs_.model_scale;
    const bool outside = (z * planes_[0] - x * planes_[1] > cull_radius || z * planes_[2] + y * planes_[3] > cull_radius ||
                         z * planes_[4] - x * planes_[5] > cull_radius || z * planes_[6] + y * planes_[7] > cull_radius);

    // Level of detail: blend radius over distance against the table's delete
    // sizes. Past a level's delete size the node fades by its blend factor,
    // and between two levels both are drawn, cross-faded (Supermodel).
    const uint32_t lod_index = (node[3] >> 12) & 0x7F;
    const bool no_lod = lod_index == 0x7F; // no table (point-light billboards)
    const float blend_radius = float16(node[9] >> 16) * attribs_.model_scale;
    float lod_scale = (attribs_.no_culling || no_lod) ? std::numeric_limits<float>::max()
                                                      : blend_radius / std::hypot(x, y, z);
    lod_scale = std::clamp(lod_scale, 0.0f, std::numeric_limits<float>::max()); // and NaN to 0
    if (!(lod_scale == lod_scale)) lod_scale = 0;
    auto lod_entry = [&](int level, int word) {
        return culling_float(lod_table_ + lod_index * 8 + static_cast<uint32_t>(level) * 2 + static_cast<uint32_t>(word));
    };
    auto delete_size = [&](int level) { return lod_entry(level, 0); };
    auto fade = [&](int level) { // a node's alpha for this level, snapped as the hardware's 1/32 steps would
        float a = std::clamp(lod_entry(level, 1) * (lod_scale - delete_size(level)), 0.0f, 1.0f);
        if (!(a == a)) a = 0;
        return a > 31.0f / 32.0f ? 1.0f : a < 1.0f / 32.0f ? 0.0f : a;
    };
    if (outside && !attribs_.no_culling) ++scene_->stats.frustum_culled;
    else if (!(no_lod || attribs_.no_culling || lod_scale >= delete_size(3))) ++scene_->stats.lod_rejected;
    if (attribs_.no_culling || (!outside && (no_lod || lod_scale >= delete_size(3)))) {
        if (flags & 8) { // a four-level LOD table at the child pointer
            int level = 0;
            for (; level < 3; ++level)
                if (lod_scale >= delete_size(level) && (mem_->culling(child + static_cast<uint32_t>(level)) & 0x1000000)) break;
            const float parent_alpha = attribs_.alpha;
            const float node_alpha = fade(level);
            // (the table's entries culling nodes when the node's word 3 has bit 29, else models, as Supermodel 77d28ee's
            // New3D.cpp DescendCullingNode decides; it went by the child pointer's bit 24 before (2026-11-10, found
            // comparing the two for issue #6))
            auto draw_level = [&](int l) {
                const uint32_t entry = mem_->culling(child + static_cast<uint32_t>(l)) & 0xFFFFFF;
                if (node[3] & 0x20000000) walk_node(entry, depth + 1);
                else add_model(entry);
            };
            attribs_.alpha = parent_alpha * node_alpha;
            draw_level(level);
            if (node_alpha < 1.0f && level != 3) { // the next level fades in as this one fades out
                attribs_.alpha = parent_alpha * (1.0f - node_alpha);
                draw_level(level + 1);
            }
        } else {
            // The fade as it is: Supermodel snaps it to 1/32 steps only for
            // the four-level table above.
            float a = no_lod ? 1.0f : std::clamp(lod_entry(3, 1) * (lod_scale - delete_size(3)), 0.0f, 1.0f);
            if (!(a == a)) a = 0;
            attribs_.alpha *= a;
            walk_pointer(child, depth + 1);
        }
    }
    matrix_ = saved_matrix;
    attribs_ = saved_attribs;
    path_ = saved_path;
    model_number_ = saved_number;
    ancestors_.pop_back();
}

void Real3dSceneBuilder::add_model(uint32_t addr) {
    if (attribs_.alpha <= 0) { // faded out
        ++scene_->stats.faded_out;
        return;
    }
    ModelRef m;
    m.matrix = matrix_;
    m.addr = addr;
    m.number = model_number_;
    m.path = path_;
    m.depth = static_cast<uint8_t>(std::min<size_t>(ancestors_.size(), Real3dScene::kAncestors));
    std::copy_n(ancestors_.begin(), m.depth, m.ancestors.begin());
    m.tex_x = attribs_.tex_x;
    m.tex_y = attribs_.tex_y;
    m.page = attribs_.page;
    m.colour_table = colour_table_;
    m.scale = attribs_.model_scale;
    m.alpha = attribs_.alpha;
    if ((addr & 0xFFFFFF) < 0x100000) ++scene_->stats.models_in_polygon_ram;
    models_.push_back(m);
    ++scene_->stats.models;
}

// A Real3D matrix: translation, then the rotation's rows.
void Real3dSceneBuilder::multiply_matrix(uint32_t index) {
    const uint32_t at = matrix_base_ + index * 12;
    auto f = [&](uint32_t i) { return culling_float(at + i); };
    Mat4 r;
    r.m = {f(3), f(6), f(9), 0, f(4), f(7), f(10), 0, f(5), f(8), f(11), 0, f(0), f(1), f(2), 1};
    matrix_ = matrix_ * r;
}

void Real3dSceneBuilder::multiply_inverse_matrix(uint32_t index) {
    const uint32_t at = matrix_base_ + index * 12;
    auto f = [&](uint32_t i) { return culling_float(at + i); };
    // Inverse of a rotation plus translation: transpose, and -R^T t.
    Mat4 r;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col) r.m[col * 4 + row] = f(3 + static_cast<uint32_t>(col * 3 + row));
    for (int row = 0; row < 3; ++row)
        r.m[12 + row] = -(f(3 + static_cast<uint32_t>(row)) * f(0) + f(6 + static_cast<uint32_t>(row)) * f(1) +
                          f(9 + static_cast<uint32_t>(row)) * f(2));
    r.m[15] = 1;
    matrix_ = matrix_ * r;
}

// Undo the rotation so far (keeping position and scale), then apply the
// eye's: the node faces the viewer (billboards).
void Real3dSceneBuilder::reset_rotation() {
    Mat4 inv = matrix_;
    std::swap(inv.m[1], inv.m[4]);
    std::swap(inv.m[2], inv.m[8]);
    std::swap(inv.m[6], inv.m[9]);
    inv.m[12] = inv.m[13] = inv.m[14] = 0;
    inv.m[15] = 1;
    for (int c = 0; c < 3; ++c) {
        const float s = std::hypot(inv.m[c * 4], inv.m[c * 4 + 1], inv.m[c * 4 + 2]);
        if (s > 0)
            for (int r = 0; r < 3; ++r) inv.m[c * 4 + r] /= s;
    }
    matrix_ = matrix_ * inv * coord_sys_;
}

bool Real3dSceneBuilder::build_fighter_idle(const Real3d& mem, Real3dScene& scene, bool santa_hat) {
    // The body is one viewport. The held sword is submitted separately.
    size_t body = viewport_models_.size();
    const ModelRef* root = nullptr;
    for (size_t i = 0; i < viewport_models_.size(); ++i) {
        const auto [begin, count] = viewport_models_[i];
        const auto refs = std::span(models_).subspan(begin, count);
        const auto waist = std::ranges::find(refs, 0x32035Cu, &ModelRef::addr);
        if (waist != refs.end() && std::ranges::find(refs, 0x31F139u, &ModelRef::addr) != refs.end()) {
            root = &*waist;
            body = i;
            break;
        }
    }
    if (!root) return false;
    std::vector<const ModelRef*> swords;
    for (const auto& ref : models_) {
        if (ref.addr != 0x5C0159 && ref.addr != 0x5C00EA) continue;
        const auto& p = ref.matrix.m;
        const auto& r = root->matrix.m;
        if (std::hypot(p[12] - r[12], p[13] - r[13], p[14] - r[14]) < 2.0f)
            swords.push_back(&ref);
    }
    if (swords.size() != 2) return false;

    scene = {};
    auto& view = scene.viewports.emplace_back();
    view.x = 278; view.y = 105; view.width = 218; view.height = 195;
    view.top = .36f; view.bottom = -view.top;
    view.right = view.top * view.width / view.height; view.left = -view.right;
    view.cota = view.height / (2 * view.top);
    view.sun = {-.45f, .38f, .81f};
    view.sun_intensity = .65f; view.ambient = .45f;

    const auto& r = root->matrix.m;
    auto center = Mat4::identity();
    center.m[12] = -r[12]; center.m[13] = -r[13]; center.m[14] = -r[14];
    auto turn = Mat4::identity();
    // Frame the side that leaves the face and the blade visible during idle.
    constexpr float angle = 2.42f;
    turn.m[0] = turn.m[10] = std::cos(angle);
    turn.m[2] = -std::sin(angle); turn.m[8] = -turn.m[2];
    auto position = Mat4::identity();
    position.m[13] = -.04f; position.m[14] = -3.65f;
    constexpr float tilt = .28f;
    auto pitch = Mat4::identity();
    pitch.m[5] = pitch.m[10] = std::cos(tilt);
    pitch.m[6] = std::sin(tilt); pitch.m[9] = -pitch.m[6];
    const Mat4 camera = position * pitch * turn * center;

    mem_ = &mem;
    scene_ = &scene;
    float foot_floor = view.top;
    auto draw = [&](const ModelRef& original) {
        auto ref = original;
        ref.matrix = camera * ref.matrix;
        // The game submits its deformed cloth from the gameplay camera.
        // Keep its reverse faces visible when the preview swings around it.
        ref.preview_cloth = ref.addr < 0x100000;
        const auto first = static_cast<uint32_t>(scene.polygons.size());
        const auto first_vertex = scene.vertices.size();
        decode_model(0, ref);
        const bool foot = ref.addr == 0x31ECD2 || ref.addr == 0x31EB53 ||
                          ref.addr == 0x321172 || ref.addr == 0x3210AB;
        if (foot) {
            for (const auto& vertex : std::span(scene.vertices).subspan(first_vertex))
                if (vertex.z < 0) foot_floor = std::min(foot_floor, vertex.y / -vertex.z);
        }
        if (santa_hat && ref.addr == 0x31F139) {
            Real3dScene::Model head;
            head.address = ref.addr;
            head.matrix = ref.matrix;
            head.first_polygon = first;
            draw_santa_hat(head, ref.alpha, true);
        }
    };
    const auto [begin, count] = viewport_models_[body];
    for (const auto& ref : std::span(models_).subspan(begin, count)) draw(ref);
    for (const auto* sword : swords) draw(*sword);

    // Place the lowest visible sole on the same baseline for every pose.
    // Shift the projection as a unit so the native joints and grip stay intact.
    if (foot_floor < view.top) {
        constexpr float floor = -.335f;
        for (auto& vertex : scene.vertices)
            vertex.y += (floor - foot_floor) * -vertex.z;
    }
    return !scene.polygons.empty();
}

void Real3dSceneBuilder::build_preview(const Real3d& mem, Real3dScene& scene,
                                       const Real3dScene::Viewport& viewport,
                                       std::span<const PreviewModel> models) {
    scene = {};
    scene.viewports.push_back(viewport);
    scene.stats.viewports = 1;
    mem_ = &mem;
    scene_ = &scene;
    for (const auto& model : models) {
        ModelRef ref{model.pose, model.address};
        ref.page = model.texture_page;
        const auto start = static_cast<uint32_t>(scene.polygons.size());
        decode_model(0, ref);
        if (model.santa_hat) {
            Real3dScene::Model head;
            head.address = model.address;
            head.matrix = model.pose;
            head.first_polygon = start;
            draw_santa_hat(head, 1.0f, true);
        }
        ++scene.stats.models;
    }
}

// ---- Polygons ----

void Real3dSceneBuilder::decode_model(size_t viewport, const ModelRef& model) {
    const Real3dScene::Viewport& vp = scene_->viewports[viewport];
    const Mat4& M = model.matrix;
    // Normals turn with the model (rotation part, normalized per use).
    auto transform = [&](const ModelVertex& v) {
        return std::array<float, 3>{M.m[0] * v.x + M.m[4] * v.y + M.m[8] * v.z + M.m[12],
                                    M.m[1] * v.x + M.m[5] * v.y + M.m[9] * v.z + M.m[13],
                                    M.m[2] * v.x + M.m[6] * v.y + M.m[10] * v.z + M.m[14]};
    };
    auto rotate = [&](float x, float y, float z) {
        std::array<float, 3> n{M.m[0] * x + M.m[4] * y + M.m[8] * z, M.m[1] * x + M.m[5] * y + M.m[9] * z,
                               M.m[2] * x + M.m[6] * y + M.m[10] * z};
        const float len = std::hypot(n[0], n[1], n[2]);
        if (len > 0)
            for (float& c : n) c /= len;
        return n;
    };

    // (its polygons as read: a model in the polygon ROM once, kept; one in polygon RAM each time, as it may change)
    if (!model_cache_.cache) model_cache_.cache = std::make_shared<ModelCache>();
    ModelCache& cache = *model_cache_.cache;
    if (cache.mem != mem_) cache.models.clear(), cache.mem = mem_;
    const std::vector<ReadPolygon>* read;
    if ((model.addr & 0xFFFFFF) >= 0x100000) {
        auto [it, fresh] = cache.models.try_emplace(model.addr);
        if (fresh) read_model(*mem_, model.addr, it->second);
        read = &it->second;
    } else {
        read_model(*mem_, model.addr, cache.scratch);
        read = &cache.scratch;
    }
    for (const ReadPolygon& r : *read) {
        const uint32_t* h = r.h;
        const uint32_t polygon_addr = r.addr;
        ++scene_->stats.polygons;
        const int n = r.n;
        const std::array<ModelVertex, 4>& v = r.v;
        const bool last = h[1] & 4;

        if ((h[0] & 0x300) != 0x300) { // not discarded
            // Colour: RGB in the header, or an entry of the colour table.
            uint32_t rgb;
            if (h[1] & 2) rgb = h[4] >> 8;
            else rgb = mem_->model(model.colour_table + ((h[4] >> 8) & 0xFFF)) & 0xFFFFFF;
            // The translator map (header 4 bit 7) scales the colour by 16.
            const float colour_scale = (h[4] & 0x80) ? 16.0f / 255.0f : 1.0f / 255.0f;
            const float cr = static_cast<float>((rgb >> 16) & 0xFF) * colour_scale, cg = static_cast<float>((rgb >> 8) & 0xFF) * colour_scale,
                        cb = static_cast<float>(rgb & 0xFF) * colour_scale;
            float alpha = (h[6] & 0x800000) ? 1.0f : static_cast<float>((h[6] >> 18) & 0x3F) / 32.0f;
            if ((h[0] & 0x300) == 0x200) alpha /= 2; // one discard bit: half as opaque (Supermodel)
            alpha *= model.alpha;
            const bool textured = h[6] & 0x400;
            const bool contour = h[6] & 0x80000000u;
            int format = static_cast<int>((h[6] >> 7) & 7);
            if (contour && format >= 1 && format <= 4) format += 7;
            // The alpha test is 1-bit; RGBA4 (format 7) has 16 levels and skips it (Supermodel).
            const bool alpha_test = contour && format != 7;
            const bool lighting = !(h[6] & 0x10000);
            const bool smooth = h[1] & 8;
            const bool fixed_shading = (h[1] & 0x20) && !smooth; // smooth shading's normals win
            const bool specular = h[0] & 0x80;
            const float uv_scale = (h[1] & 0x40) ? 1.0f : 0.125f;
            auto size = [](uint32_t s) { return 32 << (s >= 6 ? 0 : s); };
            const int tw = size((h[3] >> 3) & 7), th = size(h[3] & 7);
            const int tx = 32 * static_cast<int>(((h[4] & 0x1F) << 1) | ((h[5] >> 7) & 1)) + model.tex_x;
            const int page = static_cast<int>((h[4] >> 6) & 1) ^ model.page;
            const int ty = 32 * static_cast<int>(h[5] & 0x1F) + model.tex_y;
            // Wrap: mirrored (header 2), else repeating smoothly across the edge
            // (header 3) or clamped inside the texture; alpha-tested textures
            // never wrap smoothly (Supermodel).
            auto wrap_mode = [&](bool mirror, bool smooth_wrap) -> uint8_t {
                return mirror ? 2 : (smooth_wrap && !contour) ? 0 : 1;
            };
            const uint8_t wrap_u = wrap_mode(h[2] & 2, h[3] & 0x80), wrap_v = wrap_mode(h[2] & 1, h[3] & 0x40);
            const float fx = static_cast<float>(static_cast<int32_t>(h[1]) >> 8) / 4194304.0f,
                        fy = static_cast<float>(static_cast<int32_t>(h[2]) >> 8) / 4194304.0f,
                        fz = static_cast<float>(static_cast<int32_t>(h[3]) >> 8) / 4194304.0f;
            std::array<float, 3> face = rotate(fx, fy, fz);
            // Normals for lighting: turned with the model and divided by its
            // node's model scale, not normalized (Supermodel: a model scaled up
            // without a model scale lights brighter, clamped later).
            const float inv_scale = model.scale != 0 ? 1.0f / model.scale : 1.0f;
            auto light_normal = [&](float x, float y, float z) {
                return std::array<float, 3>{(M.m[0] * x + M.m[4] * y + M.m[8] * z) * inv_scale,
                                            (M.m[1] * x + M.m[5] * y + M.m[9] * z) * inv_scale,
                                            (M.m[2] * x + M.m[6] * y + M.m[10] * z) * inv_scale};
            };
            const float face_scale = std::hypot(M.m[0] * fx + M.m[4] * fy + M.m[8] * fz, M.m[1] * fx + M.m[5] * fy + M.m[9] * fz,
                                                M.m[2] * fx + M.m[6] * fy + M.m[10] * fz);
            // Facing away from the eye: a one-sided polygon isn't drawn; a
            // two-sided one shows its back, lit from that side (Supermodel).
            const auto p0 = transform(v[0]);
            const bool back = p0[0] * face[0] + p0[1] * face[1] + p0[2] * face[2] > 0;
            const bool double_sided = (h[1] & 0x10) || model.preview_cloth;
            if (back && !double_sided) {
                if (last) break;
                continue;
            }
            const float side = back ? -1.0f : 1.0f;
            for (float& c : face) c *= side;
            // Texture level: -log2(base / distance^2) = lod_base + 2 log2(distance)
            // (Supermodel's -log2(gl_FragCoord.w^2 * base), gl_FragCoord.w being
            // 1 / distance), base = the plane's distance from the eye along its
            // (scaled) normal * cot of the view * the polygon's texture NP
            // (header 5, 10.14): one level coarser each time the distance doubles.
            const float plane_distance = -(p0[0] * face[0] + p0[1] * face[1] + p0[2] * face[2]) * face_scale;
            const float lod_scale = plane_distance * vp.cota * static_cast<float>(h[5] >> 8) / 16384.0f;
            const float lod_base = lod_scale > 0 ? -std::log2(lod_scale) : 0.0f;
            int max_level = 0;
            for (int s = std::min(tw, th); s > 2; s >>= 1) ++max_level; // down to 2 texels

            Real3dScene::Polygon P{};
            P.first_vertex = static_cast<uint32_t>(scene_->vertices.size());
            P.vertex_count = static_cast<uint8_t>(n);
            for (int k = 0; k < n; ++k) {
                const ModelVertex& w = v[static_cast<size_t>(k)];
                const auto p = transform(w);
                const std::array<float, 3> normal = smooth ? light_normal(side * w.nx, side * w.ny, side * w.nz)
                                                           : light_normal(side * fx, side * fy, side * fz);
                // Fixed shading's value: signed, or unsigned with specular on (Supermodel).
                const float shade = specular ? static_cast<float>(w.shade) / 255.0f
                                             : (2.0f * static_cast<float>(static_cast<int8_t>(w.shade)) + 1.0f) / 255.0f;
                scene_->vertices.push_back({p[0], p[1], p[2], static_cast<float>(w.u) * uv_scale,
                                            static_cast<float>(w.v) * uv_scale, shade, normal[0], normal[1], normal[2]});
            }
            P.r = cr;
            P.g = cg;
            P.b = cb;
            P.alpha = alpha;
            // Fog intensity: header word 6 bits 11-15 / 16 (Supermodel's "light modifier").
            P.fog = static_cast<float>((h[6] >> 11) & 0x1F) / 16.0f;
            P.lit = lighting;
            P.fixed_shading = fixed_shading;
            P.specular = specular;
            P.smooth = smooth;
            P.specular_value = static_cast<float>(h[0] >> 26) / 63.0f;
            P.shininess = static_cast<int>((h[6] >> 5) & 3);
            P.viewport = static_cast<uint16_t>(viewport);
            P.textured = textured;
            P.contour = alpha_test;
            P.inverted = ((h[6] >> 24) & 0x7F) == 2;
            P.micro = textured && (h[2] & 0x10);
            P.micro_id = static_cast<int>((h[2] >> 5) & 7);
            P.micro_min_lod = static_cast<int>((h[2] >> 2) & 3);
            P.translator = h[4] & 0x80;
            P.texture_alpha = (h[6] & 7) != 0;
            // Translucent: the header's transparency on, or a node fading it
            // (Supermodel's Mesh::Render). One discard bit halves the alpha
            // but leaves an opaque polygon in the opaque pass.
            P.poly_alpha = !(h[6] & 0x800000) || model.alpha < 1.0f;
            P.trans_layer = (h[6] & 0x20000) ? 1 : 0;
            P.high_priority = h[6] & 0x10;
            P.layered = h[6] & 0x8;
            P.format = format;
            P.wrap_u = wrap_u;
            P.wrap_v = wrap_v;
            P.tx = static_cast<uint32_t>(tx);
            P.ty = static_cast<uint32_t>(ty);
            P.page_y = static_cast<uint32_t>(page) * 1024;
            P.lod_base = lod_base;
            P.max_level = max_level;
            P.tw = static_cast<uint32_t>(tw);
            P.th = static_cast<uint32_t>(th);
            P.address = polygon_addr;
            P.priority = vp.priority;
            scene_->polygons.push_back(P);
        }
        if (last) break;
    }
}

} // namespace m3
