// Local art audition only: uses the existing DIY model renderer, never runs or modifies a cabinet.
// Arguments: ROMS native-gameplay.m3d output-directory
#include "games/games.hpp"
#include "png_write.hpp"
#include "runtime/rom.hpp"
#include "runtime/real3d.hpp"
#include "runtime/real3d_scene.hpp"
#include "gpu/present.hpp"
#include "gpu/real3d_gpu.hpp"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <cstdio>
#include <algorithm>
#include <limits>

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    try {
        auto roms = m3::load_rom_set(m3::games::kSpikeoutFinalEdition, argv[1]);
        if (!roms.complete()) return 3;
        m3::Real3d mem(roms.region(m3::RomRegionId::Vrom));
        std::ifstream file(argv[2], std::ios::binary);
        std::vector<uint8_t> dump(std::istreambuf_iterator<char>(file), {});
        std::string error;
        if (!mem.load_frame_dump(dump, m3::games::kSpikeoutFinalEdition.security_key, error)) {
            std::fprintf(stderr, "%s\n", error.c_str()); return 4;
        }
        m3::Real3dSceneBuilder builder;
        m3::Real3dScene native, figure;
        builder.build(mem, native);
        if (!builder.build_fighter_idle(mem, figure, false)) {
            std::fprintf(stderr, "Dump does not contain the complete Mikhail and sword\n"); return 5;
        }
        float xmin = 100, xmax = -100, ymin = 100, ymax = -100;
        for (const auto& v : figure.vertices) if (v.z < 0) {
            xmin = std::min(xmin, v.x / -v.z); xmax = std::max(xmax, v.x / -v.z);
            ymin = std::min(ymin, v.y / -v.z); ymax = std::max(ymax, v.y / -v.z);
        }
        std::printf("Projected bounds: %g %g %g %g; %zu polygons\n", xmin, xmax, ymin, ymax, figure.polygons.size());
        gpu::Device device;
        if (!device.open_headless()) { std::fprintf(stderr, "%s\n", device.error().c_str()); return 6; }
        gpu::Real3dGpu renderer;
        constexpr int scale = 4;
        if (!renderer.open(device, scale)) return 7;
        std::filesystem::create_directories(argv[3]);
        auto draw = [&](const char* name, float cx, float cy, float halfheight) {
            auto& view = figure.viewports[0];
            view.x = view.y = 0; view.width = 496; view.height = 384;
            view.top = cy + halfheight; view.bottom = cy - halfheight;
            const float halfwidth = halfheight * view.width / view.height;
            view.left = cx - halfwidth; view.right = cx + halfwidth;
            view.cota = view.height / (2 * halfheight);
            std::vector<uint32_t> pixels;
            renderer.render(mem, figure, &pixels);
            const auto path = std::filesystem::path(argv[3]) / name;
            if (!tools::write_png(path.string(), pixels, renderer.width(), renderer.height(), true))
                throw std::runtime_error("PNG write failed");
            std::printf("Wrote %s\n", path.c_str());
        };
        const float h = ymax - ymin;
        const float halfheight = std::max(h * .54f, (xmax - xmin) * .54f * 384 / 496);
        draw("mikhail-fullbody.png", (xmin + xmax) / 2, (ymin + ymax) / 2, halfheight);
        // The approved DIY head/shoulder setup, rendered independently of the armed pose.
        constexpr uint32_t header = (1u << 23) | (1u << 20) | (2u << 17) | (2u << 14);
        std::vector<uint16_t> texels(0xAAA0 / 2 + 4);
        for (uint32_t tile = 0; tile < 8; ++tile) {
            for (size_t i = 0; i < texels.size(); i += 2) {
                const auto word = roms.read_program32(0xFF7AA304 + tile * 0xAAA0 + static_cast<uint32_t>(i * 2), 7);
                texels[i] = static_cast<uint16_t>(word);
                texels[i + 1] = static_cast<uint16_t>(word >> 16);
            }
            mem.upload_texture(header | (tile / 2 * 4) | ((tile % 2 * 4) << 7), texels);
        }
        using m3::Mat4;
        using m3::Real3dSceneBuilder;
        const Mat4 camera{{-.25f, 0, .968246f, 0, .968246f, 0, .25f, 0,
                           0, 1, 0, 0, .045f, .035f, -.95f, 1}};
        auto model = [&](uint32_t address, float x, float y, float z) {
            auto offset = Mat4::identity();
            offset.m[12] = x; offset.m[13] = y; offset.m[14] = z;
            return Real3dSceneBuilder::PreviewModel{address, camera * offset, 0};
        };
        auto upper_body = [&](uint32_t address, float x, float y, float z) {
            const Mat4 offset{{-.0617f, 0, .9981f, 0, -.9981f, 0, -.0617f, 0,
                               0, -1, 0, 0, x, y, z, 1}};
            return Real3dSceneBuilder::PreviewModel{address, camera * offset, 0};
        };
        const std::array models{
            upper_body(0x320AC7, .0886f, -.0482f, -.3660f),
            upper_body(0x320A42, .0508f, -.0483f, -.0870f),
            model(0x31F139, 0, 0, 0),
            model(0x31F447, .09473f, -.04833f, -.00440f),
            model(0x31FD7C, -.10889f, -.02051f, -.01367f),
            model(0x31FCDE, -.04394f, -.12207f, -.04346f),
            model(0x31FC40, .07374f, -.12793f, .04931f),
        };
        auto head_view = figure.viewports[0];
        builder.build_preview(mem, figure, head_view, models);
        draw("mikhail-portrait.png", 0, 0, .29f);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what()); return 1;
    }
}
