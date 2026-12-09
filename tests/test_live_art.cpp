#include "test.hpp"
#include "live_art.hpp"

#include <chrono>

int main() {
    using tools::LiveArt;
    using tools::LiveFighter;

    const auto root = std::filesystem::temp_directory_path() /
        ("spikeout-live-art-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup {
        const std::filesystem::path& root;
        ~Cleanup() { std::error_code error; std::filesystem::remove_all(root, error); }
    } cleanup{root};
    tools::create_live_art_folders(root);
    for (const char* name : tools::kLiveFighterFolders) CHECK(std::filesystem::is_directory(root / name));

    const SDL_Rect slot{10, 20, 80, 80};
    const auto tall = tools::live_art_fit(40, 80, slot);
    const auto wide = tools::live_art_fit(80, 40, slot);
    CHECK_EQ(tall.x, 30);
    CHECK_EQ(tall.y, 20);
    CHECK_EQ(tall.w, 40);
    CHECK_EQ(tall.h, 80);
    CHECK_EQ(wide.x, 10);
    CHECK_EQ(wide.y, 40);
    CHECK_EQ(wide.w, 80);
    CHECK_EQ(wide.h, 40);

    using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
    Surface fixture(SDL_CreateSurface(10, 10, SDL_PIXELFORMAT_ARGB8888), SDL_DestroySurface);
    Surface screen(SDL_CreateSurface(100, 100, SDL_PIXELFORMAT_ARGB8888), SDL_DestroySurface);
    CHECK(fixture && screen);
    if (!fixture || !screen) return 1;
    SDL_FillSurfaceRect(fixture.get(), nullptr, 0x00ffffff);
    const SDL_Rect centre{2, 2, 6, 6};
    SDL_FillSurfaceRect(fixture.get(), &centre, 0x80ff0000);
    CHECK(SDL_SavePNG(fixture.get(), (root / "spike" / "spike.png").string().c_str()));
    SDL_FillSurfaceRect(fixture.get(), &centre, 0xff0000ff);
    CHECK(SDL_SavePNG(fixture.get(), (root / "linda" / "linda.png").string().c_str()));
    std::ofstream(root / "white" / "white.png") << "bad PNG";

    LiveArt art(root);
    std::array tiles{LiveArt::Tile{LiveFighter::linda, 0, 50, true},
                     LiveArt::Tile{LiveFighter::spike, 50, 50, false}};
    constexpr uint32_t game_pixel = 0xff325673, black = 0xff000000;
    SDL_FillSurfaceRect(screen.get(), nullptr, game_pixel);
    const SDL_Rect game{25, 0, 50, 100};
    art.advance(tiles, 0);
    art.draw(screen.get(), game);
    const auto pixel = [&](int x, int y) {
        const auto* row = static_cast<const unsigned char*>(screen->pixels) + y * screen->pitch;
        return reinterpret_cast<const uint32_t*>(row)[x];
    };
    CHECK_EQ(pixel(12, 25), 0xff0000ff); // Linda can be in the first slot.
    CHECK_EQ(pixel(3, 16), black);       // Transparent canvas leaves the rail black.
    CHECK_EQ(pixel(50, 25), game_pixel);
    const auto red = pixel(87, 75);
    CHECK((red & 0xff00ffffu) == black && ((red >> 16) & 255u) >= 125 && ((red >> 16) & 255u) <= 130);

    tiles[0].fighter = LiveFighter::white; // Invalid file, and the old fighter must disappear.
    tiles[1].fighter = LiveFighter::none;
    art.advance(tiles, 0);
    art.draw(screen.get(), game);
    CHECK_EQ(pixel(12, 25), black);
    CHECK_EQ(pixel(87, 75), black);
    CHECK_EQ(pixel(50, 25), game_pixel);
    // The canonical filename wins over an earlier alphabetic name.
    SDL_FillSurfaceRect(fixture.get(), nullptr, 0xff00ff00);
    CHECK(SDL_SavePNG(fixture.get(), (root / "spike" / "01.png").string().c_str()));
    tiles[0] = {LiveFighter::spike, 0, 50, true};
    const auto draw_spike = [&](LiveArt& media, uint64_t ms) {
        media.advance(tiles, ms);
        media.draw(screen.get(), game);
        return pixel(12, 25);
    };
    LiveArt first(root);
    CHECK((draw_spike(first, 0) & 0x00ff0000u) != 0);
    CHECK((draw_spike(first, 5000) & 0x0000ff00u) == 0);
    LiveArt slideshow(root, tools::LiveArtOptions{tools::LiveArtMode::slideshow, 2});
    CHECK((draw_spike(slideshow, 0) & 0x00ff0000u) != 0);
    CHECK((draw_spike(slideshow, 1999) & 0x0000ff00u) == 0);
    CHECK_EQ(draw_spike(slideshow, 2000), 0xff00ff00u);
    CHECK((draw_spike(slideshow, 4000) & 0x00ff0000u) != 0);

    // 4x4 transparent GIF: 100 ms red, 250 ms green. The first column is transparent.
    constexpr unsigned char gif[] = {
        0x47, 0x49, 0x46, 0x38, 0x39, 0x61, 0x04, 0x00, 0x04, 0x00, 0x81, 0x00,
        0x00, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00, 0x00,
        0xff, 0x21, 0xf9, 0x04, 0x09, 0x0a, 0x00, 0x00, 0x00, 0x2c, 0x00, 0x00,
        0x00, 0x00, 0x04, 0x00, 0x04, 0x00, 0x00, 0x02, 0x0d, 0x04, 0xc3, 0x30,
        0x04, 0xc3, 0x30, 0x04, 0xc3, 0x30, 0x04, 0xc3, 0x30, 0x05, 0x00, 0x21,
        0xf9, 0x04, 0x09, 0x19, 0x00, 0x00, 0x00, 0x2c, 0x00, 0x00, 0x00, 0x00,
        0x04, 0x00, 0x04, 0x00, 0x00, 0x02, 0x0d, 0x04, 0x45, 0x51, 0x04, 0x45,
        0x51, 0x04, 0x45, 0x51, 0x04, 0x45, 0x51, 0x05, 0x00, 0x3b,
    };
    {
        std::ofstream file(root / "spike" / "spike.gif", std::ios::binary);
        file.write(reinterpret_cast<const char*>(gif), sizeof gif);
    }
    LiveArt animation(root, tools::LiveArtOptions{tools::LiveArtMode::gif, 5});
    CHECK_EQ(draw_spike(animation, 20), 0xffff0000u);
    CHECK_EQ(pixel(3, 25), black);
    CHECK_EQ(draw_spike(animation, 119), 0xffff0000u);
    CHECK_EQ(draw_spike(animation, 120), 0xff00ff00u);
    CHECK_EQ(draw_spike(animation, 369), 0xff00ff00u);
    CHECK_EQ(draw_spike(animation, 370), 0xffff0000u);

    return test::failures() == 0 ? 0 : 1;
}
