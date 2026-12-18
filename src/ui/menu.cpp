// After vf3-recomp's src/host/menu.cpp (MIT License, Copyright (c) 2026
// mr-finster: https://github.com/mr-finster/vf3-recomp), drawn through
// RmlUi's SDL GPU renderer (third_party/rmlui_sdl_gpu) instead of an SDL
// renderer, with its page, style and fonts embedded.
#include "ui/menu.hpp"

#include "ui/assets.hpp"
#include "ui/menu_translations.hpp"

#include "RmlUi_Renderer_SDL_GPU.h"
#include "qrcodegen.hpp"

#include <RmlUi/Core.h>
#include <RmlUi/Core/FontEngineInterface.h>
#include <RmlUi/Core/TextShapingContext.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <chrono>
#include <map>
#include <set>

namespace ui {

namespace {

// A progress bar's fill, glossy: its light top half and darker bottom half (styled .gt, .gb).
constexpr const char* kGloss = "<span class=\"gt\"></span><span class=\"gb\"></span>";

std::string escape(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '&') o += "&amp;";
        else if (c == '<') o += "&lt;";
        else if (c == '>') o += "&gt;";
        else o += c;
    }
    return o;
}

Rml::FontFaceHandle hud_name_font(int pixels) {
    return Rml::GetFontEngineInterface()->GetFontFaceHandle("barlow condensed", Rml::Style::FontStyle::Normal,
        Rml::Style::FontWeight(600), std::max(1, pixels));
}

int hud_name_size(const std::string& name, int preferred, int limit) {
    auto* fonts = Rml::GetFontEngineInterface();
    const Rml::TextShapingContext shaping{std::string{}};
    for (int size = preferred; size > 1; --size) {
        const auto font = hud_name_font(size);
        if (!font || fonts->GetStringWidth(font, name, shaping) <= limit) return size;
    }
    return 1;
}

// The version sets the block's width. The absolutely positioned title
// shares that width without changing it, so both lines have the same center.
constexpr const char* kNetworkBrandStyle =
    ".net-brand { position: absolute; min-width: 150dp; text-align: center; white-space: nowrap; color: #ffffff; "
    "font-size: 20dp; line-height: 1.15em; font-effect: outline(2dp #000000); } "
    ".net-brand-title { position: absolute; top: 0; left: 0; width: 100%; color: #ffd34a; font-size: 1.18em; } "
    ".net-brand-version { display: block; padding-top: 1.24em; } ";

std::string network_brand(std::string_view version, std::string_view version_label = "Version - ") {
    return "<div class='net-brand-title'>DIY Game Lab</div><div class='net-brand-version'>" +
           std::string(version_label) + escape(std::string(version)) + "</div>";
}

int initial_row(const MenuPage& p) {
    if (p.initial_selection >= 0 && static_cast<std::size_t>(p.initial_selection) < p.items.size() &&
        !p.items[static_cast<std::size_t>(p.initial_selection)].is_disabled()) return p.initial_selection;
    for (size_t i = 0; i < p.items.size(); i++)
        if (p.items[i].selectable()) return static_cast<int>(i);
    return 0;
}

Rml::Span<const Rml::byte> bytes(const Asset& a) { return {a.data, a.size}; }

// A file read from a UTF-8 path (a save's picture in the data folder, which has the user's name in it, in any
// language: Windows' fopen takes its code page).
std::FILE* open_utf8(const std::string& path) {
#ifdef _WIN32
    return _wfopen(std::filesystem::path(std::u8string(path.begin(), path.end())).wstring().c_str(), L"rb");
#else
    return std::fopen(path.c_str(), "rb");
#endif
}

// RmlUi's files: the flags' picture (flags.rcss's "src: flags.png") from the program itself, anything else
// from the disk as RmlUi's own would.
struct AssetFiles : Rml::FileInterface {
    struct Open {
        const Asset* asset = nullptr;
        std::FILE* file = nullptr;
        std::size_t at = 0;
    };
    Rml::FileHandle Open(const Rml::String& path) override {
        auto* f = new struct Open;
        if (path.size() >= 9 && path.compare(path.size() - 9, 9, "flags.png") == 0) f->asset = &assets::flags_png;
        else if (path.size() >= 13 && path.compare(path.size() - 13, 13, "platforms.png") == 0) f->asset = &assets::platforms_png;
        else if (path.ends_with("mic-speaking.png")) f->asset = &assets::mic_speaking;
        else if (path.ends_with("mic-off.png")) f->asset = &assets::mic_off;
        else if (path.ends_with("friendly-hit.png")) f->asset = &assets::friendly_hit;
        else if (path.ends_with("friendly-ko.png")) f->asset = &assets::friendly_ko;
        else if (!(f->file = open_utf8(path))) return delete f, 0;
        return reinterpret_cast<Rml::FileHandle>(f);
    }
    void Close(Rml::FileHandle h) override {
        auto* f = reinterpret_cast<struct Open*>(h);
        if (f->file) std::fclose(f->file);
        delete f;
    }
    size_t Read(void* buffer, size_t size, Rml::FileHandle h) override {
        auto* f = reinterpret_cast<struct Open*>(h);
        if (f->file) return std::fread(buffer, 1, size, f->file);
        const std::size_t n = std::min(size, f->asset->size - std::min(f->at, f->asset->size));
        std::memcpy(buffer, f->asset->data + f->at, n);
        f->at += n;
        return n;
    }
    bool Seek(Rml::FileHandle h, long offset, int origin) override {
        auto* f = reinterpret_cast<struct Open*>(h);
        if (f->file) return std::fseek(f->file, offset, origin) == 0;
        const long base = origin == SEEK_SET ? 0 : origin == SEEK_CUR ? static_cast<long>(f->at) : static_cast<long>(f->asset->size);
        if (base + offset < 0) return false;
        f->at = static_cast<std::size_t>(base + offset);
        return true;
    }
    size_t Tell(Rml::FileHandle h) override {
        auto* f = reinterpret_cast<struct Open*>(h);
        return f->file ? static_cast<size_t>(std::ftell(f->file)) : f->at;
    }
};

// The two-letter codes flags.rcss has a flag for ("flag-au: ...").
std::set<std::string> flag_codes() {
    std::set<std::string> out;
    const std::string_view s = assets::flags_rcss.text();
    for (std::size_t at = s.find("flag-"); at != std::string_view::npos; at = s.find("flag-", at + 1))
        if (at + 7 < s.size() && s[at + 7] == ':') out.emplace(s.substr(at + 5, 2));
    return out;
}

} // namespace

// The mouse over a row selects it; a click selects and uses it.
struct MenuListener : Rml::EventListener {
    Menu* menu = nullptr;
    void ProcessEvent(Rml::Event& ev) override {
        Rml::Element* e = ev.GetTargetElement();
        if (!menu->stack_.empty() && menu->stack_.back().code) { // a code page's on-screen key
            while (e && !e->IsClassSet("ckey")) e = e->GetParentNode();
            if (!e) return;
            const int k = std::atoi(e->GetId().c_str() + 1);
            if (ev.GetId() == Rml::EventId::Click) {
                menu->code_press(k);
            } else if (menu->mouse_moved_ && menu->stack_.back().code->key != k) { // (not a key redrawn under a still pointer)
                menu->select_key(k);
            }
            return;
        }
        Rml::Element* slider = e; // (a slider under the pointer: pressed or dragged, the level there)
        while (slider && !slider->IsClassSet("slider")) slider = slider->GetParentNode();
        while (e && !e->IsClassSet("row")) e = e->GetParentNode();
        if (!e || menu->stack_.empty()) return;
        const int i = std::atoi(e->GetId().c_str() + 1);
        const auto& items = menu->stack_.back().items;
        if (i < 0 || static_cast<std::size_t>(i) >= items.size() || !items[i].selectable()) return;
        const bool held = (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) != 0;
        if (ev.GetId() == Rml::EventId::Mousemove && !(slider && held)) return; // (only a drag on a slider)
        // A refreshed row under a still pointer must not change selection.
        if (ev.GetId() == Rml::EventId::Mouseover && !menu->mouse_moved_) return;
        menu->select(i);
        const MenuItem& it = menu->stack_.back().items[static_cast<size_t>(i)];
        if (slider && it.set && it.slider_max > 0) {
            if (ev.GetId() == Rml::EventId::Mousedown || ev.GetId() == Rml::EventId::Mousemove) {
                const float x0 = slider->GetAbsoluteOffset(Rml::BoxArea::Border).x;
                const float w = std::max(1.0f, slider->GetBox().GetSize(Rml::BoxArea::Border).x);
                const float share = std::clamp((ev.GetParameter<float>("mouse_x", x0) - x0) / w, 0.0f, 1.0f);
                const int level = static_cast<int>(std::lround(share * static_cast<float>(it.slider_max)));
                if (level != it.level()) {
                    it.set(level);
                    menu->build();
                }
            }
            return; // (its click is the press above)
        }
        if (ev.GetId() == Rml::EventId::Click) {
            const Rml::Element* t = ev.GetTargetElement();
            if (it.activate) menu->activate();
            else if (it.change) menu->click_change(t && t->IsClassSet("back") ? -1 : +1); // the "<": down
        }
    }
};

struct Menu::Impl {
    SDL_Window* window = nullptr;
    SDL_GPUDevice* device = nullptr;
    Rml::Context* hud_context = nullptr;
    Rml::ElementDocument* hud_doc = nullptr;
    std::string hud_markup, net_brand_version;
    HudPlayer hud_player;
    HudTeammateNames hud_teammate_names;
    HudTeammateBars hud_teammate_bars;
    int hud_teammate_extend = 0;
    bool hud_visible = false;
    int hud_extend = 0;
    int hud_left_shift = 0;
    std::unique_ptr<RenderInterface_SDL_GPU> gfx;
    Rml::Context* ctx = nullptr;
    Rml::ElementDocument* doc = nullptr;
    Rml::ElementDocument* fps = nullptr; // the frame rate (Menu::set_fps)
    MenuListener listener;
    AssetFiles files;
    std::set<std::string> flags = flag_codes();
    float ratio = 1; // (the dp scale, the window's height / 720: set as it's drawn)
    // (the seat list's round-trip times: by seat, how many digit places each keeps, and since when it has had fewer)
    struct MsWidth {
        std::size_t places = 0;
        std::chrono::steady_clock::time_point shorter_since{};
    };
    std::map<std::string, MsWidth> ms_width;
    // A length in whole pixels (the signal bars: at a scale that isn't whole, each bar's dp rounded where it lies
    // made them differ in width).
    std::string px(double dp) const { return std::to_string(std::max(1L, std::lround(dp * ratio))) + "px"; }
};

Menu::Menu() : impl_(std::make_unique<Impl>()) {}

Menu::~Menu() { shutdown(); }

void Menu::shutdown() {
    if (text_input_on_) SDL_StopTextInput(impl_->window), text_input_on_ = false;
    if (impl_->hud_context) {
        Rml::RemoveContext(impl_->hud_context->GetName());
        impl_->hud_context = nullptr;
        impl_->hud_doc = nullptr;
    }
    if (impl_->ctx) {
        Rml::RemoveContext(impl_->ctx->GetName());
        impl_->ctx = nullptr;
        impl_->doc = nullptr;
        impl_->fps = nullptr;
    }
    if (impl_->gfx) {
        Rml::Shutdown();
        impl_->gfx->Shutdown();
        impl_->gfx.reset();
    }
    open_ = false;
}

bool Menu::init(SDL_GPUDevice* device, SDL_Window* window) {
    impl_->window = window;
    impl_->device = device;
    impl_->gfx = std::make_unique<RenderInterface_SDL_GPU>(device, window);
    Rml::SetRenderInterface(impl_->gfx.get());
    Rml::SetFileInterface(&impl_->files);
    if (!Rml::Initialise()) {
        error_ = "RmlUi didn't start";
        return false;
    }
    if (!Rml::LoadFontFace(bytes(assets::font_medium), "Barlow Condensed", Rml::Style::FontStyle::Normal,
                           Rml::Style::FontWeight(500)) ||
        !Rml::LoadFontFace(bytes(assets::font_semibold), "Barlow Condensed", Rml::Style::FontStyle::Normal,
                           Rml::Style::FontWeight(600)) ||
        !Rml::LoadFontFace(bytes(assets::font_bold_italic), "Barlow Condensed", Rml::Style::FontStyle::Italic,
                           Rml::Style::FontWeight::Bold)) {
        error_ = "the menu's fonts didn't load";
        return false;
    }
    // Keep the menu's Latin typeface and use installed fonts for the other scripts.
    std::vector<std::filesystem::path> fallback_fonts;
#ifdef __APPLE__
    for (const char* name : {"/System/Library/Fonts/Hiragino Sans GB.ttc",
                             "/System/Library/Fonts/ヒラギノ角ゴシック W3.ttc",
                             "/System/Library/Fonts/Supplemental/Songti.ttc",
                             "/System/Library/Fonts/Supplemental/Arial Unicode.ttf"})
        fallback_fonts.emplace_back(name);
#elif defined(_WIN32)
    if (const char* directory = std::getenv("WINDIR"))
        for (const char* name : {"msyh.ttc", "msgothic.ttc", "malgun.ttf", "arial.ttf"})
            fallback_fonts.push_back(std::filesystem::path(directory) / "Fonts" / name);
#else
    for (const char* name : {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                             "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
                             "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"})
        fallback_fonts.emplace_back(name);
#endif
    for (const auto& font : fallback_fonts) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(font, ec)) continue;
        const auto path = font.u8string();
        Rml::LoadFontFace(std::string(path.begin(), path.end()), true);
    }
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    impl_->ctx = Rml::CreateContext("menu", Rml::Vector2i(w, h));
    if (!impl_->ctx) {
        error_ = "no RmlUi context";
        return false;
    }
    // The page with its style sheet inside (both embedded).
    std::string page(assets::menu_rml.text());
    const size_t head = page.find("</head>");
    if (head != std::string::npos)
        page.insert(head, "<style>" + std::string(assets::menu_rcss.text()) + std::string(assets::flags_rcss.text()) +
                              std::string(assets::platforms_rcss.text()) + "</style>");
    impl_->doc = impl_->ctx->LoadDocumentFromMemory(page);
    if (!impl_->doc) {
        error_ = "the menu's page didn't load";
        return false;
    }
    impl_->listener.menu = this;
    impl_->doc->AddEventListener(Rml::EventId::Mouseover, &impl_->listener);
    impl_->doc->AddEventListener(Rml::EventId::Click, &impl_->listener);
    impl_->doc->AddEventListener(Rml::EventId::Mousedown, &impl_->listener); // (a slider: pressed and dragged)
    impl_->doc->AddEventListener(Rml::EventId::Mousemove, &impl_->listener);
    // The frame rate, top right, over the game (and the menu), and a network
    // game's seats under it in the same style (each player's flag from
    // flags.rcss's sprite sheet).
    impl_->fps = impl_->ctx->LoadDocumentFromMemory(
        "<rml><head><style>" + std::string(assets::flags_rcss.text()) + std::string(assets::platforms_rcss.text()) + kNetworkBrandStyle +
        "#netbrand { display: none; right: 16dp; bottom: 65%; margin-bottom: 8dp; } "
        "body { width: 100%; height: 100%; font-family: \"Barlow Condensed\"; font-weight: 600; pointer-events: none; } "
        "#corner { position: absolute; right: 16dp; top: 10dp; } "
        "#fps { display: block; text-align: right; font-size: 26dp; color: #ffd34a; font-effect: outline(2dp #000000); } "
        "#reportsent { display: none; text-align: right; margin-top: 3dp; font-size: 22dp; color: #ffffff; "
        "font-effect: outline(2dp #000000); } "
        "#net { position: absolute; right: 16dp; top: 35%; } " // (the seats down at the side, a little above the middle: the owner's choice)
        ".head { display: flex; justify-content: flex-end; align-items: center; height: 24dp; margin-bottom: 8dp; font-size: 20dp; color: #ffd34a; font-effect: outline(2dp #000000); } "
        ".seat { display: flex; justify-content: flex-end; align-items: flex-end; height: 24dp; font-size: 20dp; "
        "color: #ffd34a; font-effect: outline(2dp #000000); } "
        ".seat.player { color: #ffffff; } .seat.fresh { color: #7fe07f; } .seat.dim { color: #9a9a9a; } "
        ".seat .ff-icon { flex-shrink: 0; width: 16dp; height: 16dp; margin: 0 2dp 3dp 0; } "
        ".seat .ff-icon.ko { margin-left: 6dp; } "
        ".seat .ff-count { flex-shrink: 0; min-width: 8dp; text-align: right; white-space: nowrap; "
        "color: #fff4db; font-size: 16dp; margin-bottom: 2dp; } "
        ".seat .ff-count.ko { margin-right: 7dp; } "
        ".account-name { font-size: 14dp; color: #a9c9ef; white-space: nowrap; } "
        ".seat .account-name { flex-shrink: 0; margin-right: 6dp; } "
        ".account-line { display: flex; justify-content: flex-end; line-height: 16dp; font-effect: outline(2dp #000000); } "
        ".seat .p { margin-right: 6dp; } .seat .name { flex-shrink: 0; white-space: nowrap; } "
        ".mic { position: relative; width: 19dp; height: 18dp; margin: 0 0 2dp 6dp; } "
        ".mic span { position: absolute; display: block; } "
        ".mic .backdrop { left: -2dp; top: -2.5dp; width: 23dp; height: 23dp; border-radius: 12dp; background-color: #171a20; } "
        ".mic .capsule { left: 7dp; top: 0; width: 4dp; height: 8dp; border: 1dp #aab1bc; border-radius: 4dp; } "
        ".mic .yoke { left: 5dp; top: 5dp; width: 8dp; height: 7dp; border: 1dp #aab1bc; "
        "border-top-width: 0; border-radius: 0 0 6dp 6dp; } "
        ".mic .stem { left: 9dp; top: 13dp; width: 2dp; height: 3dp; background-color: #aab1bc; } "
        ".mic .base { left: 6dp; top: 16dp; width: 8dp; height: 1dp; background-color: #aab1bc; } "
        ".mic.listening .stem, .mic.listening .base { background-color: #ffd34a; } "
        ".mic.listening .capsule, .mic.listening .yoke { border-color: #ffd34a; } "
        ".mic .icon { position: absolute; left: -2dp; top: -2.5dp; width: 23dp; height: 23dp; } "
        ".seat .st { margin-left: 8dp; white-space: nowrap; } "
        // (the progress bars, glossy (the owner's choice, 2026-11-17): a sunken track, the fill two halves, a light top
        // and a darker bottom (RmlUi's gradients here have two colours); yellow, the seat list's green)
        ".seat .pbar { display: inline-block; width: 60dp; height: 10dp; margin: 0 0 3dp 8dp; decorator: vertical-gradient(#08090c #262a33); "
        "border: 1dp #000000; border-radius: 5dp; } .seat .pfill { display: block; height: 100%; } "
        // (every bar's fill: its far end flat, the owner's choice; rounded only once full)
        ".seat .pfill .gt { border-radius: 4dp 0dp 0dp 0dp; } .seat .pfill .gb { border-radius: 0dp 0dp 0dp 4dp; } "
        ".seat .pfill.full .gt { border-radius: 4dp 4dp 0dp 0dp; } .seat .pfill.full .gb { border-radius: 0dp 0dp 4dp 4dp; } "
        ".gt { display: block; height: 50%; decorator: vertical-gradient(#fff6c8 #ffe06a); } "
        ".gb { display: block; height: 50%; decorator: vertical-gradient(#e8a800 #ffcf3a); } "
        ".green .gt { decorator: vertical-gradient(#d8ffd8 #8fe88f); } .green .gb { decorator: vertical-gradient(#3fae3f #6fd46f); } "
        ".red .gt { decorator: vertical-gradient(#ffd8d0 #ff8a7a); } .red .gb { decorator: vertical-gradient(#c03028 #e85a4a); } "
        // (an arcade link game's speed: a line and a bar under the seats, right-aligned; the fill grows from the right)
        ".sline { display: flex; justify-content: flex-end; height: 22dp; margin-top: 4dp; font-size: 17dp; "
        "font-effect: outline(2dp #000000); } .sline.g { color: #7fe07f; } .sline.y { color: #ffd34a; } .sline.r { color: #ff7a6a; } "
        ".sbar { display: block; width: 140dp; height: 10dp; decorator: vertical-gradient(#08090c #262a33); border: 1dp #000000; "
        "border-radius: 5dp; } .sbar .pfill { display: block; height: 100%; margin-left: auto; } " // (shrinking towards the right)
        // (its fill against the right end, so its start is the right: rounded there, its moving left end flat until full,
        // as every bar's)
        ".sbar .pfill .gt { border-radius: 0dp 4dp 0dp 0dp; } .sbar .pfill .gb { border-radius: 0dp 0dp 4dp 0dp; } "
        ".sbar .pfill.full .gt { border-radius: 4dp 4dp 0dp 0dp; } .sbar .pfill.full .gb { border-radius: 0dp 0dp 4dp 4dp; } "
        ".conn { display: flex; justify-content: flex-end; align-items: flex-end; margin-left: 8dp; } "
        ".bars { display: flex; align-items: flex-end; height: 16dp; margin-bottom: 3dp; margin-left: 5dp; } "
        ".bar { width: 3dp; margin-left: 1dp; background-color: #4a4a4a; border: 1dp #000000; } "
        ".g .on { background-color: #5fd35f; } .y .on { background-color: #ffd34a; } .r .on { background-color: #e05555; } "
        ".ms { text-align: right; white-space: nowrap; } " // (as wide as it is, against the bars: the gap after the name the same at any time; the owner's choice)
        ".dg { display: inline-block; width: 10dp; text-align: center; } " // (a digit's place: as wide as the widest)
        ".flag { width: 20dp; height: 15dp; margin: 0 6dp 3dp 0; border: 1dp #000000; } " // (as tall as the 20dp text's capitals, on their middle: measured)
        ".noflag { width: 22dp; height: 15dp; margin: 0 6dp 3dp 0; } "
        ".head .eye { width: 22dp; height: 22dp; margin: 0 3dp 0 10dp; image-color: #ffd34a; } " // (the spectators' count)
        // (the room's difficulty, a pill after the room line: the easiest green, normal grey, the hardest red)
        ".head .diff { font-size: 15dp; line-height: 18dp; height: 18dp; padding: 0 8dp; margin-left: 8dp; border-radius: 9dp; "
        "border: 1dp #000000; font-effect: none; } "
        ".diff.d0 { background-color: #5fd35f; color: #0d2a0d; } .diff.d1 { background-color: #b5e06a; color: #1f2a0d; } "
        ".diff.d2 { background-color: #c8ccd4; color: #15171c; } .diff.d3 { background-color: #ff9a3c; color: #2a1400; } "
        ".diff.d4 { background-color: #e05555; color: #ffffff; } "
        // (a spectator's banner: bottom middle, over the game, its keys as key caps)
        "#watchb { display: none; position: absolute; left: 0; width: 100%; bottom: 28dp; text-align: center; } "
        "#watchb { font-size: 22dp; color: #ffffff; font-effect: outline(2dp #000000); } "
        "#watchb .key { font-size: 15dp; padding: 0 6dp; margin: 0 2dp; border: 1dp #c8ccd4; border-radius: 4dp; "
        "background-color: #2a2e38; font-effect: none; } "
        "#watchb .pill { display: inline-block; padding: 4dp 14dp; background-color: #0b0d12d9; border: 1dp #000000; border-radius: 16dp; } "
        ".plat { width: 15dp; height: 15dp; margin: 0 6dp 3.5dp 0; } .noplat { width: 15dp; height: 15dp; margin: 0 6dp 3.5dp 0; } " // (as the flag: the capitals' height, on their line)
        ".badges { display: flex; justify-content: flex-end; height: 19dp; margin-bottom: 3dp; } " // (a seat's badges, under it)
        ".badge { font-size: 13dp; line-height: 16dp; height: 16dp; padding: 0 6dp; margin-left: 4dp; border-radius: 8dp; "
        "border: 1dp #000000; font-effect: none; } .badge.mode { background-color: #3a3f4a; color: #ffffff; } "
        ".badge.g { background-color: #5fd35f; color: #0d2a0d; } .badge.y { background-color: #ffd34a; color: #2a2000; } "
        ".badge.r { background-color: #e05555; color: #ffffff; } "
        ".pills { display: flex; justify-content: flex-end; height: 22dp; margin: 2dp 0 4dp 0; } "
        ".pill { font-size: 15dp; line-height: 18dp; height: 18dp; padding: 0 8dp; margin-left: 5dp; border-radius: 9dp; "
        "border: 1dp #000000; } "
        ".pill.delay { background-color: #3a3f4a; color: #ffffff; } "
        // (a spectator's switch taking a while: the game dimmed, still running, the new player named over it)
        "#swcover { display: none; position: absolute; left: 0; top: 0; width: 100%; height: 100%; background-color: #000000cc; } "
        "#swcover .t { position: absolute; left: 0; width: 100%; top: 44%; text-align: center; font-size: 40dp; color: #ffd34a; "
        "font-effect: outline(2dp #000000); } "
        "#loading { display: none; position: absolute; left: 0; top: 0; width: 100%; height: 100%; background-color: #0b0d12; } "
        "#loading .box { position: absolute; left: 0; width: 100%; top: 42%; text-align: center; } "
        "#loading .title { display: block; font-size: 44dp; color: #ffd34a; font-effect: outline(2dp #000000); } "
        "#loading .detail { display: block; margin-top: 10dp; font-size: 22dp; color: #c8ccd4; } "
        "#lbar { display: block; width: 420dp; height: 22dp; margin: 18dp auto 0 auto; decorator: vertical-gradient(#08090c #262a33); "
        "border: 2dp #000000; border-radius: 11dp; } "
        "#lfill { display: block; height: 100%; width: 0%; } "
        "#lfill .gt { border-radius: 9dp 0dp 0dp 0dp; } #lfill .gb { border-radius: 0dp 0dp 0dp 9dp; } "
        "#lfill.full .gt { border-radius: 9dp 9dp 0dp 0dp; } #lfill.full .gb { border-radius: 0dp 0dp 9dp 9dp; } "
        "#lpct { display: block; margin-top: 8dp; font-size: 26dp; color: #ffffff; font-effect: outline(2dp #000000); } "
        "#lsub { display: block; margin-top: 4dp; font-size: 20dp; color: #8d939e; } "
        "#lsteps { display: block; margin-top: 22dp; font-size: 20dp; color: #5d636e; } "
        "#lsteps .done { color: #5fd35f; } #lsteps .now { color: #ffffff; } #lsteps .sep { color: #3d424c; padding: 0 10dp; } "
        // (the loading screen as a question, Menu::set_loading_buttons: the start's ROM set; the reason in red)
        "#loading .detail.problem { color: #ff7a6a; } "
        "#lbtns { display: block; margin-top: 26dp; } "
        "#lbtns .b { display: block; width: 360dp; margin: 10dp auto 0 auto; padding: 7dp 0; font-size: 26dp; color: #c8ccd4; "
        "border: 2dp #3a3f4a; border-radius: 8dp; background-color: #14171e; } "
        "#lbtns .b.sel { color: #0b0d12; background-color: #ffd34a; border-color: #000000; } "
        "</style></head><body><div id=\"loading\"><div class=\"box\"><span class=\"title\" id=\"ltitle\"></span>"
        "<span id=\"lsub\"></span>"
        "<div id=\"lbar\"><div id=\"lfill\"><div class=\"gt\"></div><div class=\"gb\"></div></div></div><span id=\"lpct\"></span>"
        "<span class=\"detail\" id=\"ldetail\"></span><div id=\"lsteps\"></div><div id=\"lbtns\"></div></div></div>"
        "<div id=\"swcover\"><span class=\"t\" id=\"swtext\"></span></div><div id=\"corner\"><div id=\"fps\"></div><div id=\"reportsent\">Problem report sent</div></div><div id=\"netbrand\" class=\"net-brand\"></div><div id=\"net\"></div><div id=\"watchb\"></div></body></rml>");
    impl_->hud_context = Rml::CreateContext("play-hud", {w, h});
    if (!impl_->hud_context) {
        error_ = "no play HUD context";
        return false;
    }
    impl_->hud_doc = impl_->hud_context->LoadDocumentFromMemory(
        std::string("<rml><head><style>") +
        "body { width: 100%; height: 100%; font-family: \"Barlow Condensed\"; font-weight: 600; } "
        ".hud-text { position: absolute; color: #ffffff; font-effect: outline(2dp #000000); white-space: nowrap; } "
        ".hud-text.gold { color: #ffd34a; } "
        + std::string(kNetworkBrandStyle) +
        ".hud-img { position: absolute; } "
        "</style></head><body><div id='players'></div></body></rml>");
    if (!impl_->hud_doc) {
        error_ = "the play HUD didn't load";
        return false;
    }
    impl_->hud_doc->Show();
    return true;
}

void Menu::show_corner() {
    if (!impl_->fps) return;
    if (fps_shown_ || net_shown_ || loading_shown_ || banner_shown_ || cover_shown_ || report_sent_shown_ || !impl_->net_brand_version.empty()) impl_->fps->Show();
    else impl_->fps->Hide();
}

// (the arcade's difficulty levels as the game's test menu names them: tools::ArcadeSettings::kDifficultyNames)
constexpr const char* kDifficultyPills[] = {"EASIEST", "EASY", "NORMAL", "HARD", "HARDEST"};

void Menu::set_net_brand(std::string_view version) {
    if (!impl_->fps || version == impl_->net_brand_version) return;
    impl_->net_brand_version = version;
    if (auto* brand = impl_->fps->GetElementById("netbrand")) {
        brand->SetInnerRML(version.empty() ? std::string() : network_brand(version));
        brand->SetProperty("display", version.empty() ? "none" : "block");
    }
    show_corner();
}


void Menu::set_net(const std::vector<NetRow>& rows, const std::string& header, const NetPills& pills) {
    if (!impl_->fps) return;
    // (the spectators: an eye and their count after the header, in its colour; the input delay: each player's own now,
    // in their badges)
    // (a row centred on the text's middle: the eye on it, not on the baseline; text in spans, as a flex box draws no
    // loose text)
    std::string rml = header.empty() ? std::string()
                                     : "<div class=\"head\"><span>" + escape(header) + "</span>" +
                                           (pills.watchers > 0 ? "<img class=\"eye\" sprite=\"eye\"/><span>" + std::to_string(pills.watchers) + "</span>"
                                                               : std::string()) +
                                           (pills.difficulty >= 0 && pills.difficulty < 5
                                                ? "<span class=\"diff d" + std::to_string(pills.difficulty) + "\">" +
                                                      std::string(kDifficultyPills[pills.difficulty]) + "</span>"
                                                : std::string()) +
                                           "</div>";
    // (a platform's icon, then a flag, between the seat and the name; the icon in the row's colour, as its text; each
    // row right-aligned, its parts as wide as they are)
    const auto viewport = impl_->ctx->GetDimensions();
    const float scale = static_cast<float>(viewport.y) / 720.0f;
    const int name_size = std::max(1, static_cast<int>(20 * scale));
    const int account_size = std::max(1, static_cast<int>(14 * scale));
    auto* fonts = Rml::GetFontEngineInterface();
    const auto account_font = hud_name_font(account_size);
    const int name_limit = static_cast<int>(std::lround(std::min(312 * scale, static_cast<float>(viewport.x) * 0.28f)));
    auto has_flag = [&](const NetRow& r) { return impl_->flags.count(r.country) != 0; };
    for (const NetRow& r : rows) {
        static const char* const kLooks[] = {"you", "player", "fresh", "dim"};
        static const char* const kTints[] = {"#ffd34a", "#ffffff", "#7fe07f", "#9a9a9a"};
        rml += "<div class=\"seat " + std::string(kLooks[static_cast<int>(r.look)]) + "\">";
        if (r.friendly_fire) {
            const auto& [hits, ko] = *r.friendly_fire;
            rml += "<img class=\"ff-icon hit\" src=\"friendly-hit.png\"/>"
                   "<span class=\"ff-count hit\">" + std::to_string(hits) + "</span>"
                   "<img class=\"ff-icon ko\" src=\"friendly-ko.png\"/>"
                   "<span class=\"ff-count ko\">" + std::to_string(ko) + "</span>";
        }
        rml += "<span class=\"p\">" + escape(r.seat) + "</span>";
        if (!r.platform.empty())
            rml += "<img class=\"plat\" sprite=\"platform-" + escape(r.platform) + "\" style=\"image-color: " +
                   kTints[static_cast<int>(r.look)] + ";\"/>";
        if (has_flag(r)) rml += "<img class=\"flag\" sprite=\"flag-" + r.country + "\"/>";
        const int size = hud_name_size(r.name, name_size, name_limit);
        std::string account;
        bool account_below = false;
        if (!r.account_name.empty()) {
            const std::string text = "[" + r.account_name + "]";
            const auto name_font = hud_name_font(size);
            if (account_font && name_font) {
                const Rml::TextShapingContext shaping{std::string{}};
                const int account_width = fonts->GetStringWidth(account_font, text, shaping);
                const int name_width = fonts->GetStringWidth(name_font, r.name, shaping);
                account_below = static_cast<float>(account_width) > 104 * scale ||
                    static_cast<float>(account_width + name_width) + 6 * scale > static_cast<float>(name_limit);
            }
            const int fitted = account_below ? hud_name_size(text, account_size, name_limit) : account_size;
            account = "<span class=\"account-name\"" +
                (fitted < account_size ? " style=\"font-size:" + std::to_string(fitted) + "px;\"" : "") +
                ">" + escape(text) + "</span>";
            if (!account_below) rml += account;
        }
        rml += "<span class=\"name\"" + (size < name_size ? " style=\"font-size:" + std::to_string(size) + "px;\"" : "") +
               ">" + escape(r.name) + "</span>";
        if (r.voice == NetRow::Voice::off) {
            rml += "<div class=\"mic\"><img class=\"icon\" src=\"mic-off.png\"/></div>";
        } else if (r.voice == NetRow::Voice::speaking) {
            rml += "<div class=\"mic\"><img class=\"icon\" src=\"mic-speaking.png\"/></div>";
        } else if (r.voice != NetRow::Voice::hidden) {
            rml += r.voice == NetRow::Voice::listening ? "<div class=\"mic listening\">" : "<div class=\"mic\">";
            rml += "<span class=\"backdrop\"/><span class=\"capsule\"/><span class=\"yoke\"/><span class=\"stem\"/><span class=\"base\"/></div>";
        }
        if (!r.status.empty()) { // (our own row: none, its name at the right edge as the others' bars)
            rml += "<span class=\"st\">" + escape(r.status) + "</span>";
            if (r.progress >= 0)
                rml += "<span class=\"pbar green\"><span class=\"pfill" + std::string(r.progress >= 100 ? " full" : "") +
                       "\" style=\"width: " + std::to_string(std::clamp(r.progress, 0, 100)) + "%;\">" + kGloss + "</span></span>";
        } else if (r.bars >= 0) {
            // (the time against the bars, the gap after the name the same at any time; each digit as wide as any (the
            // font's aren't), and as many digit places as it has had until it has had fewer for 5 s: the name moves
            // only when the time keeps another number of digits a while, never back and forth: the owner's choice)
            std::string time;
            if (r.ms >= 0) {
                const std::string digits = std::to_string(r.ms);
                Impl::MsWidth& w = impl_->ms_width[r.seat];
                const auto now = std::chrono::steady_clock::now();
                if (digits.size() >= w.places) {
                    w.places = digits.size(), w.shorter_since = {};
                } else if (w.shorter_since == std::chrono::steady_clock::time_point{}) {
                    w.shorter_since = now;
                } else if (now - w.shorter_since > std::chrono::seconds(5)) {
                    w.places = digits.size(), w.shorter_since = {};
                }
                for (std::size_t k = digits.size(); k < w.places; ++k) time += "<span class=\"dg\"></span>";
                for (const char d : digits) time += std::string("<span class=\"dg\">") + d + "</span>";
                time += "&nbsp;ms";
            }
            rml += "<div class=\"conn\"><span class=\"ms\">" + time + "</span><div class=\"bars " + (r.bars >= 3 ? "g" : r.bars == 2 ? "y" : "r") + "\">";
            for (int b = 0; b < 4; ++b) // (whole pixels: Impl::px)
                rml += "<div class=\"bar" + std::string(b < r.bars ? " on" : "") + "\" style=\"height: " + impl_->px(5 + 3 * b) +
                       "; width: " + impl_->px(3) + "; margin-left: " + impl_->px(1) + "; border-width: " + impl_->px(1) + ";\"></div>";
            rml += "</div></div>";
        }
        rml += "</div>";

        if (account_below) rml += "<div class=\"account-line\">" + account + "</div>";

        // (its badges on a line of their own under it: how its machine plays, and how often it was gone back for lately
        // (few green, some yellow, many red: the bands to be tuned with real networks))
        if (!r.edition.empty() || !r.mode.empty() || r.rollbacks >= 0) {
            rml += "<div class=\"badges\">";
            if (!r.edition.empty()) rml += "<span class=\"badge mode\">" + escape(r.edition) + "</span>";
            if (!r.mode.empty()) rml += "<span class=\"badge mode\">" + escape(r.mode) + "</span>";
            if (r.rollbacks >= 0)
                rml += "<span class=\"badge " + std::string(r.rollbacks <= 2 ? "g" : r.rollbacks <= 15 ? "y" : "r") + "\">RB " +
                       std::to_string(r.rollbacks) + "</span>";
            rml += "</div>";
        }
    }
    // (an arcade link game: the game's speed under the seats, a line and the same glossy bar as the others, its colour
    // by how it goes)
    if (!pills.speed_text.empty()) {
        const char* look = pills.speed_look == 'r' ? "r" : pills.speed_look == 'y' ? "y" : "g";
        rml += "<div class=\"sline " + std::string(look) + "\"><span>" + escape(pills.speed_text) + "</span></div>";
        if (pills.speed_pct >= 0) // (the glossy bar, its fill against the right end: the owner's choices, 2026-11-18)
            rml += "<div class=\"sline\"><span class=\"sbar" + std::string(pills.speed_look == 'r' ? " red" : pills.speed_look == 'y' ? "" : " green") +
                   "\"><span class=\"pfill" + std::string(pills.speed_pct >= 100 ? " full" : "") + "\" style=\"width: " +
                   std::to_string(std::clamp(pills.speed_pct, 0, 100)) + "%;\">" + kGloss +
                   "</span></span></div>";
    }
    net_shown_ = !rows.empty() || !header.empty();
    if (rml != net_rml_) {
        net_rml_ = rml;
        if (Rml::Element* net = impl_->fps->GetElementById("net")) net->SetInnerRML(rml);
    }
    show_corner();
}

void Menu::set_loading(const std::string& title, int percent, const std::string& detail, const std::string& sub,
                       const std::vector<std::string>& steps, int step) {
    if (!impl_->fps) return;
    const bool shown = !title.empty();
    if (Rml::Element* e = impl_->fps->GetElementById("loading")) e->SetProperty("display", shown ? "block" : "none");
    if (shown) {
        const int p = std::clamp(percent, 0, 100);
        if (Rml::Element* e = impl_->fps->GetElementById("ltitle")) e->SetInnerRML(escape(status_text(title)));
        if (Rml::Element* e = impl_->fps->GetElementById("lbar")) e->SetProperty("display", percent >= 0 ? "block" : "none");
        if (Rml::Element* e = impl_->fps->GetElementById("lfill")) {
            e->SetProperty("width", std::to_string(p) + "%");
            e->SetClass("full", p >= 100); // (its end rounded only once full)
        }
        if (Rml::Element* e = impl_->fps->GetElementById("lpct"))
            e->SetInnerRML(percent >= 0 ? std::to_string(p) + "%" : std::string());
        if (Rml::Element* e = impl_->fps->GetElementById("ldetail")) e->SetInnerRML(escape(status_text(detail)));
        if (Rml::Element* e = impl_->fps->GetElementById("lsub")) e->SetInnerRML(escape(status_text(sub)));
        if (Rml::Element* e = impl_->fps->GetElementById("lsteps")) {
            std::string rml;
            for (std::size_t i = 0; i < steps.size(); ++i) {
                if (i) rml += "<span class=\"sep\">&gt;</span>";
                const int n = static_cast<int>(i);
                rml += std::string("<span class=\"") + (n < step ? "done" : n == step ? "now" : "next") + "\">" +
                       escape(translate(steps[i])) + "</span>";
            }
            e->SetInnerRML(rml);
        }
    }
    loading_shown_ = shown;
    show_corner();
}

void Menu::set_loading_buttons(const std::vector<std::string>& buttons, int selected, bool problem) {
    if (!impl_->fps) return;
    if (Rml::Element* e = impl_->fps->GetElementById("ldetail")) e->SetClass("problem", problem);
    if (Rml::Element* e = impl_->fps->GetElementById("lbtns")) {
        std::string rml;
        for (std::size_t i = 0; i < buttons.size(); ++i)
            rml += std::string("<div class=\"b") + (static_cast<int>(i) == selected ? " sel" : "") + "\">" + escape(translate(buttons[i])) + "</div>";
        e->SetInnerRML(rml);
    }
}

int Menu::loading_button_at(float x, float y) const {
    if (!impl_->fps || !loading_shown_) return -1;
    Rml::Element* list = impl_->fps->GetElementById("lbtns");
    if (!list) return -1;
    const float d = SDL_GetWindowPixelDensity(impl_->window); // (the context's pixels: the window's points times it)
    for (int i = 0; i < list->GetNumChildren(); ++i) {
        Rml::Element* b = list->GetChild(i);
        const Rml::Vector2f o = b->GetAbsoluteOffset(Rml::BoxArea::Border), s = b->GetBox().GetSize(Rml::BoxArea::Border);
        if (x * d >= o.x && y * d >= o.y && x * d < o.x + s.x && y * d < o.y + s.y) return i;
    }
    return -1;
}

void Menu::set_switch_cover(const std::string& text) {
    if (!impl_->fps) return;
    if (Rml::Element* e = impl_->fps->GetElementById("swtext")) e->SetInnerRML(escape(status_text(text)));
    if (Rml::Element* e = impl_->fps->GetElementById("swcover")) e->SetProperty("display", text.empty() ? "none" : "block");
    cover_shown_ = !text.empty();
    show_corner();
}

void Menu::set_watch_banner(const std::string& who, const std::string& note) {
    if (!impl_->fps) return;
    const bool shown = !who.empty() || !note.empty();
    if (Rml::Element* e = impl_->fps->GetElementById("watchb")) {
        if (!note.empty())
            e->SetInnerRML(std::string("<span class='pill'>") +
                           escape(status_text(note)) + "</span>");
        else if (!who.empty())
            e->SetInnerRML("<span class=\"pill\">" + escape(format("WATCHING {}", who)) + "&nbsp;&nbsp;<span class=\"key\">" + translate("LEFT") +
                           "</span><span class=\"key\">" + translate("RIGHT") +
                           "</span> / <span class=\"key\">LB</span><span class=\"key\">RB</span>&nbsp;" + translate("another player") + "</span>");
        e->SetProperty("display", shown ? "block" : "none");
    }
    banner_shown_ = shown;
    show_corner();
}

void Menu::set_report_sent(bool shown) {
    if (!impl_->fps || shown == report_sent_shown_) return;
    if (auto* element = impl_->fps->GetElementById("reportsent")) {
        element->SetProperty("display", shown ? "block" : "none");
        if (shown) element->SetInnerRML(escape(translate("Problem report sent")));
        report_sent_shown_ = shown;
        std::printf("hud: Problem report sent (%s)\n", shown ? "shown" : "hidden");
        show_corner();
    }
}

void Menu::set_footer_version(std::string version) {
    footer_version_ = std::move(version);
    if (impl_->doc) set_language(language_);
}

void Menu::set_fps(const std::string& text) {
    if (!impl_->fps) return;
    if (Rml::Element* e = impl_->fps->GetElementById("fps")) {
        e->SetInnerRML(escape(text));
        e->SetProperty("display", text.empty() ? "none" : "block");
    }
    fps_shown_ = !text.empty();
    show_corner();
}

void Menu::open(MenuPage root) {
    if (!impl_->doc) return;
    set_language(language_);
    stack_ = {std::move(root)};
    selected_stack_.clear();
    selected_ = initial_row(stack_.back());
    build();
    impl_->doc->Show();
    open_ = true;
    SDL_ShowCursor();
}

void Menu::close() {
    if (!impl_->doc) return;
    capture_ = nullptr;
    impl_->doc->Hide();
    open_ = false;
    pressed_ = false, refresh_due_ = false, held_page_.reset();
    stack_.clear();
    if (text_input_on_) SDL_StopTextInput(impl_->window), text_input_on_ = false;
    SDL_HideCursor();
}

void Menu::push(MenuPage page) {
    selected_stack_.push_back(selected_);
    stack_.push_back(std::move(page));
    selected_ = initial_row(stack_.back());
    build();
}

void Menu::pop() {
    capture_ = nullptr;
    if (stack_.size() <= 1) {
        close();
        return;
    }
    stack_.pop_back();
    selected_ = selected_stack_.back();
    selected_stack_.pop_back();
    build();
}

void Menu::replace(MenuPage page) {
    if (stack_.empty()) return;
    if (pressing()) { // (a row being pressed: put in place once it's let go, if its page is still the one shown)
        held_page_ = std::move(page), held_depth_ = stack_.size(), held_name_ = stack_.back().name.source;
        return;
    }
    held_page_.reset(); // (an older one still held: this is newer)
    stack_.back() = std::move(page);
    const MenuPage& p = stack_.back();
    const int rows = static_cast<int>(p.items.size());
    if (selected_ >= rows) selected_ = rows - 1;
    while (selected_ > 0 && !p.items[static_cast<std::size_t>(selected_)].selectable()) --selected_;
    if (selected_ < 0 || (rows && !p.items[static_cast<std::size_t>(selected_)].selectable())) selected_ = initial_row(p);
    if (open_) build();
}

void Menu::refresh() {
    if (!open_) return;
    if (pressing()) {
        refresh_due_ = true;
        return;
    }
    // (the page left where it was scrolled, not back at the selected row)
    Rml::Element* rows = impl_->doc->GetElementById("rows");
    const float top = rows->GetScrollTop();
    build();
    if (!stack_.back().text && !stack_.back().code) rows->SetScrollTop(top);
}

// A finger or the button down on a row: the rows made again under it (a network game's page, four times a second) would
// lose the press, so they wait until it's let go (a few seconds at most, a release that never comes).
bool Menu::pressing() const { return pressed_ && SDL_GetTicks() - pressed_at_ < 3000; }

void Menu::released() {
    if (!open_ || stack_.empty()) {
        held_page_.reset(), refresh_due_ = false;
        return;
    }
    if (held_page_) {
        MenuPage page = std::move(*held_page_);
        held_page_.reset();
        if (stack_.size() == held_depth_ && stack_.back().name.source == held_name_) replace(std::move(page)), refresh_due_ = false;
    }
    if (std::exchange(refresh_due_, false)) refresh();
}

std::string Menu::translate(std::string_view text) const {
    if (language_ == MenuLanguage::traditional_chinese) {
        const auto it = kTraditionalChinese.find(text);
        if (it != kTraditionalChinese.end()) return std::string(it->second);
    }
    return std::string(text);
}

std::string Menu::status_text(std::string_view text) const {
    if (language_ == MenuLanguage::english) return std::string(text);
    if (const auto found = kTraditionalChinese.find(text); found != kTraditionalChinese.end())
        return std::string(found->second);

    // Only apply patterns to messages emitted by the game. The inserted name,
    // address, path or service reply is kept verbatim.
    struct Pattern {
        std::string_view prefix;
        std::string_view suffix;
        std::string_view message;
    };
    static constexpr Pattern patterns[] = {
        {"Can't offer a game: ", "", "Can't offer a game: {}"},
        {"No lobby: ", "", "No lobby: {}"},
        {"Joining ", "...", "Joining {}..."},
        {"Watching ", "...", "Watching {}..."},
        {"Can't join: ", "", "Can't join: {}"},
        {"Can't watch: ", "", "Can't watch: {}"},
        {"the host refused: ", "", "the host refused: {}"},
        {"Report kept for retry. ", "", "Report kept for retry. {}"},
        {"Received: report #", "", "Received: report #{}"},
        {"Issue #", "", "Issue #{}"},
        {"Finding the room: ", "", "Finding the room: {}"},
        {"CAN'T LOAD: ", "", "CAN'T LOAD: {}"},
        {"CAN'T HOST: ", "", "CAN'T HOST: {}"},
        {"CAN'T JOIN: ", "", "CAN'T JOIN: {}"},
        {"SWITCHING TO ", "...", "SWITCHING TO {}..."},
        {"", " removed from the room", "{} removed from the room"},
        {"Can't log in: ", "", "Can't log in: {}"},
        {"its folder can't be written to (", ")", "its folder can't be written to ({})"},
        {"", " left the game", "{} left the game"},
        {"", "'s connection was lost", "{}'s connection was lost"},
        {"", " isn't ready", "{} isn't ready"},
        {"", " is watching (the game in progress)", "{} is watching (the game in progress)"},
        {"", " is watching", "{} is watching"},
        {"", " stopped watching (not answering)", "{} stopped watching (not answering)"},
        {"", " stopped watching", "{} stopped watching"},
        {"", " left", "{} left"},
    };
    for (const auto& pattern : patterns) {
        const auto overhead = pattern.prefix.size() + pattern.suffix.size();
        if (text.size() > overhead && text.starts_with(pattern.prefix) && text.ends_with(pattern.suffix))
            return format(pattern.message, text.substr(pattern.prefix.size(), text.size() - overhead));
    }
    // Session messages have fixed delimiters around their variable data. Match
    // the whole message so a player's name never goes through translation.
    static constexpr std::string_view diagnostics[] = {
        "our cabinet's frame not moved (the room too near it): ours from frame {}",
        "{} watches on one board: the backups to it",
        "{} watches on every board again",
        "{} goes on watching, through this machine",
        "{} said goodbye: its cabinet let go",
        "{} is watching until their PC keeps up (the seat kept, the room plays on)",
        "{} steps aside after frame {}: too slow for the room, watching until their PC keeps up (the seat kept, idle)",
        "every board's state (frame {}, kept from {} ms ago) to {}, watching",
        "the game reached {} (watching): {} KB in {} at {} KB/s",
        "every board's state from the host: frame {}",
        "put back in step with the host's boards at frame {}",
        "every board's state at frame {}: {} chunks of it sent to the joiner, {} left to the host (ours differ)",
        "every board's state: chunk {} not as planned: asked of the host",
        "every board's state at frame {}: all {} chunks here ({})",
        "every board's state: {} chunks not come (nothing for 15 s): asked of the host",
        "every board's state: {} chunks not come from a quiet helper: asked of the host",
        "the game coming from the host: {} KB",
        "watching {} (the game in progress): the host let us in",
        "watching {}",
        "the host left: watching through {}",
        "every board's state at frame {} coming in {} chunks ({} KB) from {} players",
        "{} asks for every board's state",
        "the room's timing plan {} from seat {}: {}",
        "seat {} retired its fighter and is open",
        "{} dropped: idle from frame {} ({} ms after it went quiet here)",
        "{} dropped: idle from frame {}",
        "the host left while we joined: asking {}, the room's host now, for every board's state",
        "the host left: this machine hosts the room now (port {})",
        "the host left: {} hosts the room now",
        "seat {} taken from frame {}",
        "seat {}'s cabinet not taken after all (frame {}): its player not gaining on the room, watching until their PC keeps up (the seat kept)",
        "out of step with {}: asking for its boards",
        "the host isn't answering: the room is closed (seat {}, quiet {} ms)",
        "every board's state (frame {}, {} KB) to {}",
        "every board's state (frame {}, {} KB) to {}, watching",
        "every board's state for a joiner at frame {}: {} other player(s) asked to send parts of it",
        "every board's state (frame {}, {} KB, {} KB packed in {} chunks) to {} joiner(s): {} chunks from here, the rest from {} other player(s)",
        "the room's timing plan {} (ours, the authority's): {}",
    };
    for (std::string_view pattern : diagnostics) {
        std::vector<std::string_view> fields;
        auto rest = text;
        auto key = pattern;
        const auto first = key.find("{}");
        const auto head = key.substr(0, first);
        if (!rest.starts_with(head)) continue;
        rest.remove_prefix(head.size());
        key.remove_prefix(head.size());
        while (key.starts_with("{}")) {
            key.remove_prefix(2);
            const auto next = key.find("{}");
            const auto delimiter = key.substr(0, next);
            const auto at = next == std::string_view::npos
                ? (rest.ends_with(delimiter) ? rest.size() - delimiter.size() : std::string_view::npos)
                : rest.find(delimiter);
            if (at == std::string_view::npos) break;
            fields.push_back(rest.substr(0, at));
            rest.remove_prefix(at + delimiter.size());
            key.remove_prefix(delimiter.size());
        }
        if (!key.empty() || !rest.empty()) continue;

        const auto translated = translate(pattern);
        std::string_view output = translated;
        std::string result;
        for (const auto field : fields) {
            const auto at = output.find("{}");
            if (at == std::string_view::npos) return std::string(text);
            result.append(output.substr(0, at));
            result.append(field);
            output.remove_prefix(at + 2);
        }
        result.append(output);
        return result;
    }
    return std::string(text);
}

std::string Menu::display(const MenuText& text) const {
    if (text.localized) return *text.localized;
    return text.translatable ? translate(text.source) : text.source;
}

void Menu::set_language(MenuLanguage language) {
    language_ = language;
    if (!impl_->doc) return;
    const bool chinese = language_ == MenuLanguage::traditional_chinese;
    impl_->doc->GetElementById("title")->SetInnerRML(translate("PAUSED"));
    if (!footer_version_.empty())
        impl_->doc->GetElementById("ver")->SetInnerRML(escape(format("DIY Game Lab Edition · {}", footer_version_)));
    impl_->doc->GetElementById("hint-en")->SetProperty("display", chinese ? "none" : "inline");
    impl_->doc->GetElementById("hint-zh")->SetProperty("display", chinese ? "inline" : "none");
}

void Menu::build() {
    const MenuPage& p = stack_.back();
    const bool has_room_roster = std::any_of(p.items.begin(), p.items.end(), [](const MenuItem& item) {
        return !item.room_players.empty();
    });
    impl_->doc->GetElementById("rows")->SetClass("room-roster", has_room_roster);
    impl_->doc->GetElementById("note")->SetClass("room-roster", has_room_roster);
    std::string crumb;
    for (size_t i = 1; i < stack_.size(); i++) crumb += (i > 1 ? "  /  " : "") + display(stack_[i].name);
    impl_->doc->GetElementById("crumb")->SetInnerRML(escape(crumb));
    if (!p.side || p.text || p.code) { // (a page with a QR code fills it below; one with a side picture keeps its box)
        impl_->doc->GetElementById("qrbox")->SetInnerRML("");
        side_on_ = false;
    }
    // Text and code pages accept the characters produced by the system keyboard layout.
    const bool accepts_text = p.text || p.code;
    if (accepts_text && !text_input_on_) text_input_on_ = SDL_StartTextInput(impl_->window);
    else if (!accepts_text && text_input_on_) SDL_StopTextInput(impl_->window), text_input_on_ = false;
    if (p.text) {
        build_text();
        return;
    }
    if (p.code) {
        build_code();
        return;
    }
    std::string rml;
    for (size_t i = 0; i < p.items.size(); i++) {
        const MenuItem& it = p.items[i];
        // (a save's row: its picture from the disk, as RmlUi joins a path: a drive's path whole; elsewhere one more '/',
        // as it takes one off an absolute path)
        std::string picture;
        if (it.tall) {
            std::string src = it.image;
            for (char& ch : src)
                if (ch == '\\') ch = '/';
#ifndef _WIN32
            if (!src.empty() && src[0] == '/') src = "/" + src;
#endif
            picture = src.empty() ? "<div class=\"thumb none\"></div>" : "<img class=\"thumb\" src=\"" + escape(src) + "\"/>";
        }
        if (it.button) { // (a button: a pill in the middle, its label only)
            // (a long label, "WAITING FOR <a 12-letter name> TO BE READY", in a smaller font: the pill's width holds ~34
            // capitals at its own size)
            rml += "<div class=\"row btn" + std::string(it.button_on ? " on" : "") + (it.dim ? " dim" : "") + (it.info ? " info" : "") +
                   (it.label.source.size() > 28 ? " long" : "") +
                   (static_cast<int>(i) == selected_ ? " selected" : "") + "\" id=\"r" + std::to_string(i) + "\"><span class=\"label\">" +
                   escape(display(it.label)) + "</span></div>";
            continue;
        }
        const bool two_lines = it.tall || !it.detail.empty();
        rml += "<div class=\"row" + std::string(it.info ? " info" : "") +
               (it.tall ? " tall" : two_lines ? " has-detail" : "") +
               (it.dim || it.is_disabled() ? " dim" : "") + (static_cast<int>(i) == selected_ && !it.is_disabled() ? " selected" : "") +
               "\" id=\"r" + std::to_string(i) + "\">" + picture + "<span class=\"label\">";
        if (two_lines) rml += "<span class=\"line\">";
        if (impl_->flags.count(it.country)) rml += "<img class=\"flag\" sprite=\"flag-" + it.country + "\"/>";
        rml += escape(display(it.label));
        if (!it.room_access_label.empty())
            rml += "<span class=\"room-access\"> · " + escape(it.room_access_label) + "</span>";
        if (it.watchers > 0) rml += "<img class=\"eye\" sprite=\"eye\"/>" + std::to_string(it.watchers);
        if (two_lines) rml += "</span><span class=\"detail\">" + escape(it.detail) + "</span>";
        rml += "</span>";
        if (it.estimate_ms >= 0) { // (the same bars as the seat list's, by the same bands)
            const int ms = it.estimate_ms, bars = ms < 40 ? 4 : ms < 80 ? 3 : ms < 140 ? 2 : 1;
            rml += "<span class=\"speed\"><span class=\"bars " + std::string(bars >= 3 ? "g" : bars == 2 ? "y" : "r") + "\">";
            for (int b = 0; b < 4; ++b)
                rml += "<span class=\"bar" + std::string(b < bars ? " on" : "") + "\" style=\"height: " + impl_->px(4 + 4 * b) +
                       "; width: " + impl_->px(4) + "; margin-left: " + impl_->px(2) + "; border-width: " + impl_->px(1) + ";\"></span>";
            rml += "</span><span>~" + std::to_string(ms) + " ms</span></span>"; // (its own span: loose text in a flex box isn't drawn)
        }
        // (a bar: its fill as wide as the share done; its end flat until it's full; an arcade link room's links coloured
        // by their grade, shorter beside a pill)
        const char* look = it.progress_look == 'g' ? " green" : it.progress_look == 'r' ? " red" : "";
        const std::string shorter = it.badge.empty() ? "" : " short";
        if (it.progress >= 0)
            rml += "<span class=\"pbar" + shorter + look + "\"><span class=\"pfill" + std::string(it.progress >= 100 ? " full" : "") +
                   "\" style=\"width: " + std::to_string(std::clamp(it.progress, 0, 100)) + "%;\">" + kGloss + "</span></span>";
        const bool slider = it.slider_max > 0 && it.level;
        if (slider) { // (the bar's look; past the mark (100%) the fill orange)
            auto share = [&](int v) { return std::to_string(std::clamp(v * 100 / it.slider_max, 0, 100)); };
            const int level = std::clamp(it.level(), 0, it.slider_max), mark = it.slider_mark;
            const bool over = mark >= 0 && level > mark, full = level >= it.slider_max;
            rml += "<span class=\"pbar slider\"><span class=\"pfill" + std::string(full && !over ? " full" : "") +
                   "\" style=\"width: " + share(over ? mark : level) + "%;\">" + kGloss + "</span>";
            if (over)
                rml += "<span class=\"pfill over" + std::string(full ? " full" : "") + "\" style=\"left: " + share(mark) +
                       "%; width: " + share(level - mark) + "%;\">" + kGloss + "</span>";
            rml += "</span>";
        }
        if (it.value) {
            rml += slider ? "<span class=\"value svalue\">" : it.progress >= 0 ? "<span class=\"value pvalue" + shorter + "\">" : "<span class=\"value\">"; // (beside a bar: a fixed width)
            if (it.change) rml += "<span class=\"arrow back\">&lt;&nbsp;&nbsp;</span>";
            rml += escape(display(it.value()));
            if (it.change) rml += "<span class=\"arrow\">&nbsp;&nbsp;&gt;</span>";
            rml += "</span>";
        }
        if (!it.badge.empty()) // (a pill at the end: READY, WAITING)
            rml += "<span class=\"rbadge" + std::string(it.badge_look ? std::string(" ") + it.badge_look : std::string()) + "\">" +
                   escape(translate(it.badge)) + "</span>";
        rml += "</div>";
    }
    // (a QR code beside the rows, never under them (a short window would cut it): its modules as squares, a light
    // border of two around them)
    std::string qr;
    if (!p.qr.empty()) {
        const qrcodegen::QrCode code = qrcodegen::QrCode::encodeText(p.qr.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
        for (int y = -2; y < code.getSize() + 2; ++y) {
            qr += "<div class=\"qrrow\">";
            for (int x = -2; x < code.getSize() + 2; ++x) qr += code.getModule(x, y) ? "<span class=\"qm\"></span>" : "<span class=\"ql\"></span>";
            qr += "</div>";
        }
    }
    if (p.side) show_side();
    else impl_->doc->GetElementById("qrbox")->SetInnerRML(qr);
    impl_->doc->GetElementById("rows")->SetInnerRML(rml);
    scroll_to_selected();
    show_help();
}

// ---- A code page (MenuPage::code) ----
// The code's box, then the on-screen keyboard: its letters kCodeColumns a
// row, and a row of Delete and Join (each half the width).
namespace {
constexpr int kCodeColumns = 8;
}

void Menu::build_code() {
    const CodeInput& c = *stack_.back().code;
    const int letters = static_cast<int>(c.alphabet.size());
    std::string rml = "<div id=\"codebox\">";
    for (std::size_t i = 0; i < c.length; ++i)
        rml += std::string("<span class=\"slot") + (i == c.text.size() ? " cur" : "") + "\">" +
               (i < c.text.size() ? escape(std::string(1, c.text[i])) : std::string("&nbsp;")) + "</span>";
    rml += "</div>";
    auto key = [&](int k, const std::string& text, const char* more) {
        rml += std::string("<span class=\"ckey") + more + (k == c.key ? " sel" : "") + "\" id=\"k" + std::to_string(k) + "\">" +
               escape(text) + "</span>";
    };
    for (int k = 0; k < letters; ++k) {
        if (k % kCodeColumns == 0) rml += "<div class=\"krow\">";
        const char letter = c.alphabet[static_cast<std::size_t>(k)];
        key(k, letter == ' ' ? translate("SPACE") : std::string(1, letter), letter == ' ' ? " space" : "");
        if (k % kCodeColumns == kCodeColumns - 1 || k == letters - 1) rml += "</div>";
    }
    rml += "<div class=\"krow\">";
    key(letters, translate("DELETE"), " wide");
    key(letters + 1, translate(c.done_label), c.text.size() >= c.min_length ? " wide ready" : " wide");
    rml += "</div>";
    impl_->doc->GetElementById("rows")->SetInnerRML(rml);
    impl_->doc->GetElementById("note")->SetInnerRML(escape(display(stack_.back().note)));
}

// Another on-screen key selected, the keys left as they are: made again (build_code) as a finger went down on one, the
// key it pressed was gone before it lifted, so the first touch only selected and a second typed (the owner's iPad,
// 2026-12-11).
void Menu::select_key(int k) {
    CodeInput& c = *stack_.back().code;
    if (auto* old = impl_->doc->GetElementById("k" + std::to_string(c.key))) old->SetClass("sel", false);
    c.key = k;
    if (auto* e = impl_->doc->GetElementById("k" + std::to_string(k))) e->SetClass("sel", true);
}

void Menu::code_move(int dx, int dy) {
    CodeInput& c = *stack_.back().code;
    const int letters = static_cast<int>(c.alphabet.size());
    const int rows = (letters + kCodeColumns - 1) / kCodeColumns + 1; // (the last: Delete, Join)
    int row = c.key < letters ? c.key / kCodeColumns : rows - 1;
    int col = c.key < letters ? c.key % kCodeColumns : c.key == letters ? 0 : kCodeColumns / 2;
    if (row == rows - 1) col = (col + dx * (kCodeColumns / 2) + kCodeColumns) % kCodeColumns; // (two keys)
    else col = (col + dx + kCodeColumns) % kCodeColumns;
    row = (row + dy + rows) % rows;
    if (row == rows - 1) c.key = col < kCodeColumns / 2 ? letters : letters + 1;
    else c.key = std::min(row * kCodeColumns + col, letters - 1);
    build_code();
}

void Menu::code_type(const std::string& typed) {
    CodeInput& c = *stack_.back().code;
    for (char ch : typed) {
        const char up = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        if (c.text.size() < c.length && c.alphabet.find(up) != std::string::npos) c.text += up;
    }
    if (c.text.size() == c.length) c.key = static_cast<int>(c.alphabet.size()) + 1; // (full: on to the done key, for a pad)
    build_code();
}

void Menu::code_press(int k) {
    std::shared_ptr<CodeInput> c = stack_.back().code; // (kept: Join may pop the page)
    const int letters = static_cast<int>(c->alphabet.size());
    c->key = k;
    if (k < letters) {
        code_type(std::string(1, c->alphabet[static_cast<std::size_t>(k)]));
    } else if (k == letters) {
        if (!c->text.empty()) c->text.pop_back();
        build_code();
    } else if (c->text.size() >= c->min_length && c->done) {
        auto f = c->done;
        f(c->text);
    } else {
        build_code();
    }
}

// ---- A text page (MenuPage::text) ----
void Menu::build_text() {
    const TextInput& t = *stack_.back().text;
    std::string shown = t.password ? std::string(t.text.size(), '*') : escape(t.text);
    if (!t.password) shown += "<u>" + escape(t.composition) + "</u>";
    if (t.multiline)
        for (std::size_t at; (at = shown.find('\n')) != std::string::npos;) shown.replace(at, 1, "<br/>");
    impl_->doc->GetElementById("rows")->SetInnerRML(std::string("<div id=\"textbox\"") + (t.multiline ? " class=\"multi\"" : "") +
                                                    ">" + shown + "<span class=\"tcursor\">|</span></div>");
    impl_->doc->GetElementById("note")->SetInnerRML(escape(display(stack_.back().note)));
}

void Menu::text_type(const std::string& typed) {
    TextInput& t = *stack_.back().text;
    t.composition.clear();
    for (std::size_t i = 0; i < typed.size();) { // (a character at a time: UTF-8's lead byte says how long)
        const unsigned char lead = static_cast<unsigned char>(typed[i]);
        const std::size_t n = lead < 0x80 ? 1 : lead >> 5 == 6 ? 2 : lead >> 4 == 14 ? 3 : lead >> 3 == 30 ? 4 : 1;
        std::string ch = typed.substr(i, n);
        i += n;
        if (ch == "\r") continue;
        if (ch == "\n" && !t.multiline) continue;
        if (ch == "\t") ch = " ";
        if (!t.allowed.empty() && (ch.size() != 1 || t.allowed.find(ch[0]) == std::string::npos)) continue;
        if (t.text.size() + ch.size() > t.max_bytes) break;
        t.text += ch;
    }
    build_text();
}

bool Menu::text_event(const SDL_Event& e) {
    TextInput& t = *stack_.back().text;
    auto submit = [&] {
        if (!t.composition.empty() || !t.done) return;
        if (t.validate && !t.validate(t.text)) {
            impl_->doc->GetElementById("note")->SetInnerRML(escape(translate(t.invalid_note)));
            return;
        }
        auto done = t.done;
        const std::string typed = t.text;
        done(typed);
    };
    switch (e.type) {
    case SDL_EVENT_TEXT_EDITING:
        t.composition = e.edit.text;
        build_text();
        return true;
    case SDL_EVENT_TEXT_INPUT: text_type(e.text.text); return true;
    case SDL_EVENT_KEY_DOWN:
        if (!t.composition.empty()) return true;
        switch (e.key.scancode) {
        case SDL_SCANCODE_ESCAPE: if (!e.key.repeat) pop(); return true;
        case SDL_SCANCODE_BACKSPACE:
            while (!t.text.empty() && (static_cast<unsigned char>(t.text.back()) & 0xC0) == 0x80) t.text.pop_back(); // (a whole character)
            if (!t.text.empty()) t.text.pop_back();
            build_text();
            return true;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
            if (e.key.repeat) return true;
            if (t.multiline && (e.key.mod & SDL_KMOD_SHIFT)) {
                text_type("\n");
            } else {
                submit();
            }
            return true;
        default: break;
        }
        if ((e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) && e.key.key == SDLK_V)
            if (char* clip = SDL_GetClipboardText()) {
                text_type(clip);
                SDL_free(clip);
            }
        return true; // (other keys: their text comes as text input)
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_SOUTH:
        case SDL_GAMEPAD_BUTTON_START:
            submit();
            break;
        case SDL_GAMEPAD_BUTTON_EAST: pop(); break;
        case SDL_GAMEPAD_BUTTON_BACK:
        case SDL_GAMEPAD_BUTTON_GUIDE: close(); break;
        default: break;
        }
        return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_KEY_UP: return true;
    default: return false;
    }
}

// The keyboard types (and pastes), Backspace deletes a letter, Delete all
// of them, Enter joins; the arrows, a pad and the mouse use the on-screen
// keyboard. Esc / B: back.
bool Menu::code_event(const SDL_Event& e) {
    CodeInput& c = *stack_.back().code;
    const int letters = static_cast<int>(c.alphabet.size());
    switch (e.type) {
    case SDL_EVENT_TEXT_INPUT: code_type(e.text.text); return true;
    case SDL_EVENT_TEXT_EDITING: return true;
    case SDL_EVENT_KEY_DOWN: {
        switch (e.key.scancode) {
        case SDL_SCANCODE_ESCAPE: if (!e.key.repeat) pop(); return true;
        case SDL_SCANCODE_BACKSPACE: code_press(letters); return true;
        case SDL_SCANCODE_DELETE:
            c.text.clear();
            build_code();
            return true;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER: if (!e.key.repeat) code_press(letters + 1); return true;
        case SDL_SCANCODE_SPACE: // (if permitted, the space comes through SDL_EVENT_TEXT_INPUT)
            if (c.alphabet.find(' ') == std::string::npos && !e.key.repeat) code_press(c.key);
            return true;
        case SDL_SCANCODE_LEFT: code_move(-1, 0); return true;
        case SDL_SCANCODE_RIGHT: code_move(+1, 0); return true;
        case SDL_SCANCODE_UP: code_move(0, -1); return true;
        case SDL_SCANCODE_DOWN: code_move(0, +1); return true;
        default: break;
        }
        if ((e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) && e.key.key == SDLK_V) {
            if (char* clip = SDL_GetClipboardText()) {
                code_type(clip);
                SDL_free(clip);
            }
        }
        return true;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: code_move(0, -1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: code_move(0, +1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: code_move(-1, 0); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: code_move(+1, 0); break;
        case SDL_GAMEPAD_BUTTON_SOUTH: code_press(c.key); break;
        case SDL_GAMEPAD_BUTTON_EAST: pop(); break;
        case SDL_GAMEPAD_BUTTON_NORTH: code_press(letters); break;
        case SDL_GAMEPAD_BUTTON_START: code_press(letters + 1); break;
        case SDL_GAMEPAD_BUTTON_BACK:
        case SDL_GAMEPAD_BUTTON_GUIDE: close(); break;
        default: break;
        }
        return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        const int dir = e.gaxis.value < -16000 ? -1 : e.gaxis.value > 16000 ? 1 : 0;
        if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
            if (dir && dir != stick_y_) code_move(0, dir);
            stick_y_ = dir;
        } else if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX) {
            if (dir && dir != stick_x_) code_move(dir, 0);
            stick_x_ = dir;
        }
        return true;
    }
    case SDL_EVENT_MOUSE_WHEEL: return true;
    default: return false; // (the mouse: the keys' own events)
    }
}

// A long page scrolls inside #rows: the selected row kept in view.
void Menu::scroll_to_selected() {
    Rml::Element *rows = impl_->doc->GetElementById("rows"), *e = impl_->doc->GetElementById("r" + std::to_string(selected_));
    if (!rows || !e) return;
    impl_->doc->UpdateDocument(); // the rows' layout, for their positions
    const float top = e->GetOffsetTop(), h = e->GetOffsetHeight(), view = rows->GetClientHeight();
    float st = rows->GetScrollTop();
    if (top < st) st = top;
    else if (top + h > st + view) st = top + h - view;
    rows->SetScrollTop(st);
}

void Menu::capture(std::string prompt, std::function<bool(const SDL_Event&)> on_event) {
    capture_ = std::move(on_event);
    set_capture_prompt(std::move(prompt));
}

void Menu::set_capture_prompt(std::string prompt) {
    capture_prompt_ = std::move(prompt);
    show_help();
}

void Menu::show_help() {
    auto* note = impl_->doc->GetElementById("note");
    if (capture_) {
        note->SetInnerRML("<span class=\"key\">" + escape(translate(capture_prompt_)) + "</span>");
        return;
    }
    const MenuPage& p = stack_.back();
    const auto sel = static_cast<size_t>(selected_);
    const MenuItem* item = sel < p.items.size() ? &p.items[sel] : nullptr;
    const MenuText& help_text = item && !item->help.source.empty() ? item->help : p.note;
    const std::string help = display(help_text);
    if (!item || item->room_players.empty()) {
        note->SetInnerRML(escape(help));
        return;
    }

    std::string rml;
    for (const auto& player : item->room_players)
        rml += "<span class=\"room-player\">" + escape(player) + "</span>";
    if (!help.empty()) rml += "<span class=\"room-status\">" + escape(help) + "</span>";
    note->SetInnerRML(rml);
}

void Menu::show_side() {
    const MenuPage& p = stack_.back();
    if (!side_on_) {
        impl_->doc->GetElementById("qrbox")->SetInnerRML("<div id=\"sb\"></div><div id=\"sf\"></div>");
        side_on_ = true;
        side_fx_rml_.clear();
    }
    impl_->doc->GetElementById("sb")->SetInnerRML(p.side(selected_));
    const std::string fx = p.side_fx ? p.side_fx(selected_) : std::string();
    if (fx != side_fx_rml_) {
        side_fx_rml_ = fx;
        impl_->doc->GetElementById("sf")->SetInnerRML(fx);
    }
}

void Menu::select(int i) {
    const MenuPage& p = stack_.back();
    if (i < 0 || i >= static_cast<int>(p.items.size()) || !p.items[static_cast<size_t>(i)].selectable() || i == selected_) return;
    if (auto* old = impl_->doc->GetElementById("r" + std::to_string(selected_))) old->SetClass("selected", false);
    selected_ = i;
    if (auto* e = impl_->doc->GetElementById("r" + std::to_string(selected_))) e->SetClass("selected", true);
    if (p.side) show_side(); // (its picture follows the row)
    scroll_to_selected();
    show_help();
}

void Menu::move(int d) {
    const MenuPage& p = stack_.back();
    const int n = static_cast<int>(p.items.size());
    int i = selected_;
    for (int k = 0; k < n; k++) {
        i = (i + d + n) % n;
        if (p.items[static_cast<size_t>(i)].selectable()) {
            select(i);
            return;
        }
    }
}

void Menu::change(int d) {
    if (stack_.empty() || static_cast<size_t>(selected_) >= stack_.back().items.size()) return;
    if (!stack_.back().items[static_cast<std::size_t>(selected_)].selectable()) return; // closed by a change
    auto f = stack_.back().items[static_cast<size_t>(selected_)].change; // a copy: it may rebuild the pages
    if (!f) return;
    f(d);
    refresh();
}

// A click: a step (the "<" down, anywhere else up), and from either end round
// to the other, so a choice that stops at its ends can't look stuck to a mouse.
void Menu::click_change(int d) {
    auto value = [&] {
        if (stack_.empty() || static_cast<size_t>(selected_) >= stack_.back().items.size()) return std::string("\x01gone");
        const MenuItem& it = stack_.back().items[static_cast<size_t>(selected_)];
        return it.value ? it.value().source : std::string();
    };
    const std::string was = value();
    change(d);
    if (value() != was) return;
    for (int n = 0; n < 64; n++) { // at an end: to the other one
        const std::string at = value();
        if (at == "\x01gone") break;
        change(-d);
        if (value() == at) break;
    }
}

// A binding back to none: Delete on a keyboard, Y on a pad.
void Menu::clear() {
    if (stack_.empty() || static_cast<size_t>(selected_) >= stack_.back().items.size()) return;
    auto f = stack_.back().items[static_cast<size_t>(selected_)].clear;
    if (!f) return;
    f();
    refresh();
}

void Menu::activate() {
    if (stack_.empty() || static_cast<size_t>(selected_) >= stack_.back().items.size()) return;
    const MenuItem& it = stack_.back().items[static_cast<size_t>(selected_)];
    if (!it.selectable()) return;
    if (it.activate) {
        auto f = it.activate; // a copy: it may push, pop or close
        f();
        if (open_) refresh();
    } else if (it.change) {
        change(+1);
    }
}

bool Menu::handle_event(const SDL_Event& e) {
    if (!open_) return false;
    if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION) mouse_moved_ = false;
    if (capture_) {
        switch (e.type) {
        case SDL_EVENT_KEY_DOWN:
            if (e.key.repeat) return true;
            if (e.key.scancode == SDL_SCANCODE_ESCAPE) {
                capture_ = nullptr;
                build();
                return true;
            }
            [[fallthrough]];
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
            auto f = capture_;
            if (f(e)) {
                capture_ = nullptr;
                build();
            }
            return true;
        }
        case SDL_EVENT_KEY_UP:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_WHEEL: return true;
        default: break;
        }
    }
    if (!stack_.empty() && stack_.back().text && text_event(e)) return true;
    if (!stack_.empty() && stack_.back().code && code_event(e)) return true;
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
        switch (e.key.scancode) {
        case SDL_SCANCODE_UP: move(-1); break;
        case SDL_SCANCODE_DOWN: move(+1); break;
        case SDL_SCANCODE_LEFT: change(-1); break;
        case SDL_SCANCODE_RIGHT: change(+1); break;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
        case SDL_SCANCODE_SPACE:
            if (static const bool tell = std::getenv("SPIKEOUT_MENU_KEYS") != nullptr; tell && !stack_.empty()) { // (tests driving it)
                std::printf("spikeout: menu: Enter on \"%s\" (item %d of %zu on \"%s\")%s\n",
                            static_cast<size_t>(selected_) < stack_.back().items.size() ? stack_.back().items[static_cast<size_t>(selected_)].label.source.c_str() : "?",
                            selected_, stack_.back().items.size(), stack_.back().name.source.c_str(), e.key.repeat ? " (a repeat)" : "");
                std::fflush(stdout);
            }
            if (!e.key.repeat) activate();
            break;
        case SDL_SCANCODE_ESCAPE:
        case SDL_SCANCODE_BACKSPACE:
            if (!e.key.repeat) pop();
            break;
        case SDL_SCANCODE_DELETE:
            if (!e.key.repeat) clear();
            break;
        default: break;
        }
        return true;
    case SDL_EVENT_KEY_UP: return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        switch (e.gbutton.button) {
        case SDL_GAMEPAD_BUTTON_DPAD_UP: move(-1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_DOWN: move(+1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_LEFT: change(-1); break;
        case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: change(+1); break;
        case SDL_GAMEPAD_BUTTON_SOUTH: activate(); break;
        case SDL_GAMEPAD_BUTTON_EAST: pop(); break;
        case SDL_GAMEPAD_BUTTON_NORTH: clear(); break;
        case SDL_GAMEPAD_BUTTON_START:
        case SDL_GAMEPAD_BUTTON_BACK:
        case SDL_GAMEPAD_BUTTON_GUIDE:
        case SDL_GAMEPAD_BUTTON_TOUCHPAD: close(); break;
        default: break;
        }
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_UP: return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        // The left stick moves like the d-pad, once per push.
        const int dir = e.gaxis.value < -16000 ? -1 : e.gaxis.value > 16000 ? 1 : 0;
        if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
            if (dir && dir != stick_y_) move(dir);
            stick_y_ = dir;
        } else if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX) {
            if (dir && dir != stick_x_) change(dir);
            stick_x_ = dir;
        }
        return true;
    }
    case SDL_EVENT_MOUSE_MOTION: {
        mouse_moved_ = true;
        const float d = SDL_GetWindowPixelDensity(impl_->window);
        impl_->ctx->ProcessMouseMove(static_cast<int>(e.motion.x * d), static_cast<int>(e.motion.y * d), 0);
        return true;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (e.button.button == SDL_BUTTON_LEFT) {
            pressed_ = true, pressed_at_ = SDL_GetTicks();
            impl_->ctx->ProcessMouseButtonDown(0, 0);
        } else if (e.button.button == SDL_BUTTON_RIGHT) {
            pop();
        }
        return true;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.button == SDL_BUTTON_LEFT) {
            pressed_ = false; // (what the click does is shown at once)
            impl_->ctx->ProcessMouseButtonUp(0, 0);
            released();
        }
        return true;
    case SDL_EVENT_MOUSE_WHEEL:
        mouse_moved_ = false;
        if (e.wheel.y != 0) move(e.wheel.y > 0 ? -1 : +1);
        return true;
    default: return false;
    }
}

void Menu::set_play_hud(bool visible, int extend, int hud_shift, const HudPlayer& player,
                        const HudTeammateNames& teammate_names) {
    impl_->hud_visible = visible;
    impl_->hud_extend = extend;
    impl_->hud_left_shift = std::clamp(hud_shift, 0, extend);
    impl_->hud_player = player;
    impl_->hud_teammate_names = teammate_names;
}

void Menu::set_teammate_hud_bars(const HudTeammateBars& bars, int extend) {
    impl_->hud_teammate_bars = bars;
    impl_->hud_teammate_extend = extend;
}

void Menu::render_play_hud(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, uint32_t width, uint32_t height,
                          std::span<const HudViewport> views, std::string_view version, bool in_window) {
    if (!impl_->hud_doc) return;
    std::string markup;
    const auto px = [](float v) { return std::to_string(std::lround(v)) + "px"; };
    if (!views.empty() && views.front().seat >= 0 && !version.empty()) {
        const float scale = static_cast<float>(height) / 720.0f;
        const auto rightmost = std::max_element(views.begin(), views.end(), [](const auto& a, const auto& b) {
            return a.x + a.width < b.x + b.width;
        });
        const int rail_width = static_cast<int>(width) - rightmost->x - rightmost->width;
        const float brand_width = rail_width > 0 ? static_cast<float>(rail_width) : 132 * scale;
        markup += "<div class='net-brand' style='right:0px;bottom:" + px(8 * scale) +
                      ";min-width:0px;width:" + px(brand_width) +
                      ";font-size:" + px(14 * scale) + ";'>" + network_brand(version, "Version ") + "</div>";
    }
    for (const auto& view : views) {
        const float sx = static_cast<float>(view.width) / 496.0f, sy = static_cast<float>(view.height) / 384.0f;
        const auto position = [&](float x, float y) {
            return "left:" + px(static_cast<float>(view.x) + x * sx) + ";top:" +
                   px(static_cast<float>(view.y) + y * sy) + ";";
        };
        const auto label = [&](std::string_view text, float x, float y, float size, bool gold, std::string extra = {}) {
            markup += std::string("<div class='hud-text") + (gold ? " gold" : "") + "' style='" +
                      position(x, y) + "font-size:" + px(size * sy) + ";" + extra + "'>" +
                      escape(std::string(text)) + "</div>";
        };
        const auto image = [&](const char* source, float x, float y, float size) {
            markup += std::string("<img class='hud-img' src='") + source + "' style='" + position(x, y) +
                      "width:" + px(size * sx) + ";height:" + px(size * sy) + ";'/>";
        };
        const auto fit_name = [](const std::string& name, float max_size, float column_width) {
            auto* fonts = Rml::GetFontEngineInterface();
            const int baseline = std::max(1, static_cast<int>(std::round(max_size)));
            const auto handle = fonts->GetFontFaceHandle("Barlow Condensed", Rml::Style::FontStyle::Normal,
                Rml::Style::FontWeight(600), baseline);
            const int width = handle ? fonts->GetStringWidth(handle, name, {std::string{}}) : 0;
            return width > 0 ? max_size * std::min(1.0f, column_width / static_cast<float>(width)) : max_size;
        };
        if (view.name_width > 0 && !view.player.name.empty()) {
            const float scale = static_cast<float>(height) / 720.0f;
            const float name_width = static_cast<float>(view.name_width);
            const float size = fit_name(view.player.name, 23.0f * scale, name_width);
            markup += std::string("<div class='hud-text") + (view.player.local ? " gold" : "") +
                      "' style='left:" + px(static_cast<float>(view.name_x)) +
                      ";top:" + px(static_cast<float>(view.name_y >= 0 ? view.name_y : view.y) + 5 * scale) +
                      ";width:" + px(name_width) +
                      ";text-align:center;overflow:hidden;text-overflow:ellipsis;font-size:" + px(size) + ";'>" +
                      escape(view.player.name) + "</div>";
        }
        const std::string name = view.player.name.empty() && view.seat >= 0
            ? std::to_string(view.seat + 1) + "P" : view.player.name;
        if (!name.empty()) {
            // The in-game voice group sits to the right of the arcade's Super Attack icons.
            const bool in_game = view.seat < 0;
            const float voice_x = in_game ? 139.0f : 2.0f;
            const float voice_width = in_game ? 52.0f : 46.0f;
            const float mic_x = voice_x + (voice_width - 18) / 2;
            const float mic_y = in_game ? 46.0f : 73.0f;
            const float status_y = in_game ? 67.0f : 94.0f;
            const float line_height = in_game ? 8.0f : 9.0f;
            const std::string column = "width:" + px(voice_width * sx) + ";text-align:center;overflow:hidden;text-overflow:ellipsis;";
            if (in_game) {
                const int preferred = static_cast<int>(std::lround(12 * sy));
                const int size = hud_name_size(name, preferred, static_cast<int>(std::lround(288 * sx)));
                label(name, 4, 92, static_cast<float>(size) / sy, view.player.local);
            } else {
                const float size = fit_name(name, 12.0f * sy, 46 * sx);
                label(name, 2, 56, std::max(7.0f, size / sy), view.player.local, column);
            }
            if (view.player.speaking) image("mic-speaking.png", mic_x, mic_y, 18);
            else if (view.player.voice_visible) {
                const std::string colour = view.player.voice_armed ? "#ffd34a" : "#aab1bc";
                markup += "<div style='position:absolute;" + position(mic_x, mic_y) + "'>";
                const auto part = [&](float x, float y, float w, float h, std::string style) {
                    markup += "<span style='position:absolute;left:" + px(x * sx) + ";top:" + px(y * sy) +
                              ";width:" + px(w * sx) + ";height:" + px(h * sy) + ";" + style + "'/>";
                };
                const std::string border = "border:" + px(std::max(1.0f, sy)) + " " + colour + ";";
                part(7, 0, 4, 8, border + "border-radius:" + px(4 * sy) + ";");
                part(5, 5, 8, 7, border + "border-top-width:0;border-radius:0 0 " + px(6 * sy) + " " + px(6 * sy) + ";");
                part(9, 13, 2, 3, "background-color:" + colour + ";");
                part(6, 16, 8, 1, "background-color:" + colour + ";");
                if (!view.player.voice_armed) part(9, 0, 2, 18, "background-color:#aab1bc;transform:rotate(-43deg);");
                markup += "</div>";
            }
            // Reserve the microphone's space even when it is not currently speaking.
            // Draw each line through the same escaped HUD text path as the player name.
            std::string_view remaining = view.player.voice_status;
            for (int line = 0; !remaining.empty() && line < 3; ++line) {
                const auto end = remaining.find('\n');
                const auto text = remaining.substr(0, end);
                if (!text.empty())
                    label(text, voice_x, status_y + static_cast<float>(line) * line_height, std::min(8.0f, 86.0f / static_cast<float>(text.size())), true, column);
                remaining = end == remaining.npos ? std::string_view{} : remaining.substr(end + 1);
            }
        }
    }
    if (in_window) {
        const int extend = impl_->hud_teammate_extend;
        const float full_width = static_cast<float>(496 + 2 * extend);
        const float scale = std::min(static_cast<float>(width) / full_width, static_cast<float>(height) / 384);
        const float left = (static_cast<float>(width) - full_width * scale) / 2;
        const float top = (static_cast<float>(height) - 384 * scale) / 2;
        for (std::size_t seat = 0; seat < impl_->hud_teammate_bars.size(); ++seat) {
            const auto& bar = impl_->hud_teammate_bars[seat];
            const auto& name = impl_->hud_teammate_names[seat];
            if (bar.right == 0 || name.empty()) continue;
            constexpr float gap = 4, margin = 3, max_column = 128;
            const int preferred = std::max(1, static_cast<int>(std::lround(12 * scale)));
            const int minimum = std::max(1, static_cast<int>(std::lround(9 * scale)));
            float name_x = static_cast<float>(extend + bar.right) + gap;
            const float right = bar.name_right_limit > 0
                ? static_cast<float>(extend + bar.name_right_limit) : full_width;
            float column = std::min(max_column, right - name_x - margin);
            int size = hud_name_size(name, preferred, static_cast<int>(column * scale));
            const bool before_fighter = column <= 0 || size < minimum;
            if (before_fighter) {
                const float end = static_cast<float>(extend + bar.fighter_left) - gap;
                column = std::min(max_column, end - margin);
                if (column <= 0) continue;
                name_x = end - column;
                size = std::max(minimum, hud_name_size(name, preferred, static_cast<int>(column * scale)));
            }
            markup += "<div class='hud-text' style='left:" + px(left + name_x * scale) +
                      ";top:" + px(top + static_cast<float>(bar.top + 1) * scale) + ";width:" + px(column * scale) +
                      (before_fighter ? ";text-align:right" : ";text-align:left") +
                      ";line-height:" + px(14 * scale) + ";overflow:hidden;text-overflow:ellipsis;font-size:" +
                      px(static_cast<float>(size)) + ";'>" + escape(name) + "</div>";
        }
    }
    if (markup != impl_->hud_markup) {
        impl_->hud_doc->GetElementById("players")->SetInnerRML(markup);
        impl_->hud_markup = std::move(markup);
    }
    impl_->hud_context->SetDimensions({static_cast<int>(width), static_cast<int>(height)});
    impl_->hud_context->SetDensityIndependentPixelRatio(static_cast<float>(height) / 720.0f);
    impl_->hud_context->Update();
    impl_->gfx->BeginFrame(cmd, target, width, height);
    impl_->hud_context->Render();
    impl_->gfx->EndFrame();
}

bool Menu::capture_play_hud(uint32_t width, uint32_t height, std::span<const HudViewport> views,
                           std::string_view version, std::vector<HudPixel>& result) {
    auto* device = impl_->device;
    const auto format = SDL_GetGPUSwapchainTextureFormat(device, impl_->window);
    const bool rgba = format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM || format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB;
    const bool bgra = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM || format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
    if (!rgba && !bgra) return false;
    SDL_GPUTextureCreateInfo texture{};
    texture.type = SDL_GPU_TEXTURETYPE_2D;
    texture.format = format;
    texture.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    texture.width = width;
    texture.height = height;
    texture.layer_count_or_depth = texture.num_levels = 1;
    auto* target = SDL_CreateGPUTexture(device, &texture);
    SDL_GPUTransferBufferCreateInfo buffer{};
    buffer.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    buffer.size = width * height * 4;
    auto* download = target ? SDL_CreateGPUTransferBuffer(device, &buffer) : nullptr;
    auto* cmd = download ? SDL_AcquireGPUCommandBuffer(device) : nullptr;
    bool complete = false;
    if (cmd) {
        SDL_GPUColorTargetInfo clear{};
        clear.texture = target;
        clear.load_op = SDL_GPU_LOADOP_CLEAR;
        clear.store_op = SDL_GPU_STOREOP_STORE;
        auto* render = SDL_BeginGPURenderPass(cmd, &clear, 1, nullptr);
        if (render) {
            SDL_EndGPURenderPass(render);
            render_play_hud(cmd, target, width, height, views, version);
        }
        auto* copy = render ? SDL_BeginGPUCopyPass(cmd) : nullptr;
        if (!copy) {
            SDL_CancelGPUCommandBuffer(cmd);
            SDL_ReleaseGPUTransferBuffer(device, download);
            SDL_ReleaseGPUTexture(device, target);
            return false;
        }
        SDL_GPUTextureRegion from{};
        from.texture = target;
        from.w = width;
        from.h = height;
        from.d = 1;
        SDL_GPUTextureTransferInfo to{};
        to.transfer_buffer = download;
        to.pixels_per_row = width;
        to.rows_per_layer = height;
        SDL_DownloadFromGPUTexture(copy, &from, &to);
        SDL_EndGPUCopyPass(copy);
        if (auto* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd)) {
            if (SDL_WaitForGPUFences(device, true, &fence, 1)) {
                if (const auto* pixels = static_cast<const uint32_t*>(SDL_MapGPUTransferBuffer(device, download, false))) {
                    result.clear();
                    for (uint32_t i = 0; i < width * height; ++i) {
                        uint32_t pixel = pixels[i];
                        if (!(pixel >> 24)) continue;
                        if (rgba) pixel = (pixel & 0xff00ff00u) | ((pixel & 0xffu) << 16) | ((pixel >> 16) & 0xffu);
                        result.push_back({i, pixel});
                    }
                    SDL_UnmapGPUTransferBuffer(device, download);
                    complete = true;
                }
            }
            SDL_ReleaseGPUFence(device, fence);
        }
    }
    if (download) SDL_ReleaseGPUTransferBuffer(device, download);
    if (target) SDL_ReleaseGPUTexture(device, target);
    return complete;
}

void Menu::render(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* swapchain, uint32_t width, uint32_t height) {
    if (impl_->hud_visible) {
        const float full_width = static_cast<float>(496 + 2 * impl_->hud_extend);
        const float scale = std::min(static_cast<float>(width) / full_width, static_cast<float>(height) / 384);
        const HudViewport view{static_cast<int>(std::lround((width - full_width * scale) / 2 +
                                                              (impl_->hud_extend - impl_->hud_left_shift) * scale)),
                               static_cast<int>(std::lround((height - 384 * scale) / 2)),
                               static_cast<int>(std::lround(496 * scale)), static_cast<int>(std::lround(384 * scale)),
                               impl_->hud_player};
        render_play_hud(cmd, swapchain, width, height, {&view, 1}, {}, true);
    }
    if ((!open_ && !fps_shown_ && !net_shown_ && !loading_shown_ && !banner_shown_ && !cover_shown_ && !report_sent_shown_ && impl_->net_brand_version.empty()) || !impl_->ctx) return;
    impl_->ctx->SetDimensions(Rml::Vector2i(static_cast<int>(width), static_cast<int>(height)));
    impl_->ratio = static_cast<float>(height) / 720.0f;
    impl_->ctx->SetDensityIndependentPixelRatio(static_cast<float>(height) / 720.0f);
    impl_->ctx->Update();
    impl_->gfx->BeginFrame(cmd, swapchain, width, height);
    impl_->ctx->Render();
    impl_->gfx->EndFrame();
}

} // namespace ui
