#include "diy_pad_bindings.hpp"
#include "ui/menu.hpp"
#include "appeal_input.hpp"
#include "test.hpp"
#include <chrono>
#include <iostream>

using namespace tools;
namespace fs = std::filesystem;
constexpr auto thank = static_cast<std::size_t>(Action::ThankYou);

static SDL_Gamepad* virtual_pad() {
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.name = "DIY binding regression controller";
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    return SDL_OpenGamepad(SDL_AttachVirtualJoystick(&desc));
}
static void release(SDL_Gamepad* pad) {
    auto* joy = SDL_GetGamepadJoystick(pad);
    for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b) CHECK(SDL_SetJoystickVirtualButton(joy, b, false));
    for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; ++a)
        CHECK(SDL_SetJoystickVirtualAxis(joy, a, a >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? -32768 : 0));
    SDL_UpdateJoysticks();
}
static void press(SDL_Gamepad* pad, int code) {
    auto* joy = SDL_GetGamepadJoystick(pad);
    if (code < kPadAxis) CHECK(SDL_SetJoystickVirtualButton(joy, code - 1, true));
    else CHECK(SDL_SetJoystickVirtualAxis(joy, (code - kPadAxis) / 2, (code - kPadAxis) % 2 ? 32767 : -32768));
    SDL_UpdateJoysticks();
}
static void drain(ui::Menu* menu = nullptr) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) if (menu) menu->handle_event(e);
}
static Settings empty() {
    Settings s;
    for (auto& buttons : s.pad_buttons) buttons.fill(0);
    return s;
}
static int saved_code(const Settings& s, DiyPadTarget target) {
    if (target.kind == DiyPadKind::Voice) return s.voice_button;
    if (target.kind == DiyPadKind::Bot) return s.bot_buttons[target.index];
    return s.pad_buttons[target.player][target.index];
}
int main(int argc, char** argv) {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (argc == 7 && std::string_view(argv[1]) == "--reload") {
        CHECK(SDL_Init(SDL_INIT_GAMEPAD));
        const auto s = load_settings(argv[2]);
        const DiyPadTarget target{static_cast<DiyPadKind>(std::atoi(argv[4])), static_cast<std::size_t>(std::atoi(argv[3])),
            static_cast<std::size_t>(std::atoi(argv[5]))};
        const int code = std::atoi(argv[6]);
        CHECK_EQ(saved_code(s, target), code);
        if (target.kind == DiyPadKind::Voice) CHECK_EQ(s.voice_pad_player, static_cast<int>(target.player));
        auto* pad = virtual_pad();
        CHECK(pad);
        if (pad) {
            release(pad); drain();
            DiyBotEvents events; events.synchronize({pad}, pad);
            press(pad, code);
            CHECK(diy_pad_active(s, target, pad, code));
            if (target.kind == DiyPadKind::Bot) {
                int fired = 0;
                SDL_Event event;
                while (SDL_PollEvent(&event)) {
                    const auto presses = events.observe(s, pad, event);
                    dispatch_diy_bot(s, pad, presses, true, [&](std::size_t i) {
                        CHECK_EQ(i, target.index); ++fired; return true;
                    });
                }
                CHECK_EQ(fired, 1);
                CHECK(!dispatch_diy_bot(s, pad, {}, true, [&](std::size_t) { ++fired; return true; }));
                CHECK_EQ(fired, 1);
            }
            release(pad);
            CHECK(!diy_pad_active(s, target, pad, code));
            const auto id = SDL_GetGamepadID(pad);
            SDL_CloseGamepad(pad); SDL_DetachVirtualJoystick(id);
        }
        SDL_Quit();
        return test::failures() ? 1 : 0;
    }
    const auto folder = fs::temp_directory_path() / ("spikeout-diy-pad-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(folder);
    const auto path = folder / "settings.ini";
    CHECK(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD));
    auto* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB, false, nullptr);
    auto* window = SDL_CreateWindow("DIY controls regression", 800, 600, SDL_WINDOW_HIDDEN);
    CHECK(device); CHECK(window);
    if (!device || !window) { std::cerr << SDL_GetError() << '\n'; return 2; }
    CHECK(SDL_ClaimWindowForGPUDevice(device, window));
    ui::Menu menu;
    CHECK(menu.init(device, window));
    if (!menu.error().empty()) std::cerr << menu.error() << '\n';
    auto* p1 = virtual_pad(); auto* p2 = virtual_pad();
    CHECK(p1); CHECK(p2);
    if (!p1 || !p2) return 2;
    release(p1); release(p2); drain();
    const auto restart = [&](DiyPadTarget target, int code) {
        const std::string exe = fs::absolute(argv[0]).string(), file = path.string();
        const std::string player = std::to_string(target.player), kind = std::to_string(static_cast<int>(target.kind));
        const std::string index = std::to_string(target.index), input = std::to_string(code);
        const char* args[]{exe.c_str(), "--reload", file.c_str(), player.c_str(), kind.c_str(), index.c_str(), input.c_str(), nullptr};
        auto* process = SDL_CreateProcess(args, true);
        CHECK(process);
        if (!process) return;
        int exit_code = -1;
        CHECK(SDL_WaitProcess(process, true, &exit_code)); CHECK_EQ(exit_code, 0);
        SDL_DestroyProcess(process);
    };
    int cases = 0;
    for (const auto kind : {DiyPadKind::Action, DiyPadKind::Voice, DiyPadKind::Bot}) {
      for (std::size_t variant = 0; variant < (kind == DiyPadKind::Action ? 5u : 1u); ++variant) {
        for (std::size_t player = 0; player < (kind == DiyPadKind::Bot ? 1u : 2u); ++player) {
            // Exhaust all standard SDL buttons, including D-pad, plus extra buttons exposed by SDL.
            for (int code = 1; code <= SDL_GAMEPAD_BUTTON_COUNT; ++code) {
                if (code == pad_button(SDL_GAMEPAD_BUTTON_GUIDE) || code == pad_button(SDL_GAMEPAD_BUTTON_TOUCHPAD)) continue;
                auto s = empty();
                const DiyPadTarget target{kind, player, kind == DiyPadKind::Action ? static_cast<std::size_t>(Action::Sword) + variant : 0u};
                s.pad_buttons[1 - player][static_cast<std::size_t>(Action::Jump)] = code;
                auto* chosen = player ? p2 : p1; auto* other = player ? p1 : p2;
                bool changed = false;
                ui::MenuPage page{"Controls", "", {}};
                page.items.push_back({"Bind", "", {}, {}, [&] {
                    capture_diy_pad(menu, s, target, SDL_GetGamepadID(chosen), "Press input", [&] { changed = true; });
                }});
                menu.open(std::move(page));
                SDL_Event enter{}; enter.type = SDL_EVENT_KEY_DOWN; enter.key.scancode = SDL_SCANCODE_RETURN;
                menu.handle_event(enter);
                CHECK(menu.capturing());
                press(other, code); drain(&menu);
                CHECK(menu.capturing()); CHECK(!changed);
                CHECK(!diy_pad_active(s, target, chosen, code));
                release(other); drain(&menu);
                press(chosen, code); drain(&menu);
                CHECK(changed); CHECK(!menu.capturing()); CHECK(menu.is_open());
                CHECK_EQ(saved_code(s, target), code);
                CHECK(diy_pad_active(s, target, chosen, code));
                CHECK(save_settings(path, s));
                menu.close();
                release(chosen); drain();
                restart(target, code); ++cases;
            }
        }
    }
    }
    // All six axes; left-stick directions are occupied by original implicit movement unless explicitly reassigned.
    for (int axis = 0; axis < SDL_GAMEPAD_AXIS_COUNT; ++axis) {
        for (int positive = 0; positive < 2; ++positive) {
            if (axis >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER && !positive) continue;
            const int code = pad_axis(static_cast<SDL_GamepadAxis>(axis), positive != 0);
            for (const auto kind : {DiyPadKind::Action, DiyPadKind::Voice, DiyPadKind::Bot}) {
                auto s = empty();
                const DiyPadTarget target{kind, 0, kind == DiyPadKind::Action ? thank : 0u};
                if (axis <= SDL_GAMEPAD_AXIS_LEFTY) {
                    CHECK_EQ(diy_pad_occupied(s, target, code), "Movement");
                    s.pad_buttons[0][static_cast<std::size_t>(Action::Up)] = pad_axis(SDL_GAMEPAD_AXIS_LEFTY, false);
                    if (code == s.pad_buttons[0][static_cast<std::size_t>(Action::Up)]) continue;
                }
                bool changed = false;
                menu.open({"Controls", "", {}});
                capture_diy_pad(menu, s, target, SDL_GetGamepadID(p1), "Press input", [&] { changed = true; });
                press(p1, code); drain(&menu);
                CHECK(changed); CHECK(!menu.capturing());
                CHECK(diy_pad_active(s, target, p1, code));
                CHECK(save_settings(path, s));
                menu.close(); release(p1); drain(); restart(target, code); ++cases;
            }
        }
    }
    // Same-pad collisions and releasing/rebinding, including the exact Jump B -> LT -> Thank you B report.
    {
        auto s = empty();
        const int b = pad_button(SDL_GAMEPAD_BUTTON_EAST), lt = pad_axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, true);
        s.pad_buttons[0][static_cast<std::size_t>(Action::Jump)] = b;
        const DiyPadTarget target{DiyPadKind::Action, 0, thank};
        CHECK_EQ(diy_pad_occupied(s, target, b), "Jump");
        CHECK(!assign_diy_pad(s, target, b));
        s.pad_buttons[0][static_cast<std::size_t>(Action::Jump)] = lt;
        CHECK(assign_diy_pad(s, target, b)); CHECK(save_settings(path, s)); restart(target, b);
        press(p1, b);
        AppealInput appeals;
        CHECK(diy_pad_active(s, target, p1, b));
        bool emitted = false;
        for (int frame = 0; frame < 12; ++frame) emitted |= appeals.sample(0xff, 1, true, false) != 0xff;
        CHECK(emitted); release(p1); drain();
        CHECK(assign_diy_pad(s, target, b));
        const DiyPadTarget voice{DiyPadKind::Voice, 0};
        CHECK(!assign_diy_pad(s, voice, b));
        s.pad_buttons[0][thank] = 0;
        CHECK(assign_diy_pad(s, voice, b));
        CHECK(!assign_diy_pad(s, target, b));
        const DiyPadTarget p2target{DiyPadKind::Action, 1, thank};
        CHECK(assign_diy_pad(s, p2target, b));
        s.voice_button = 0;
        CHECK(assign_diy_pad(s, target, b));
        CHECK(!assign_diy_pad(s, {DiyPadKind::Bot, 0, 0}, b));
        s.pad_buttons[0][thank] = 0;
        CHECK(assign_diy_pad(s, {DiyPadKind::Bot, 0, 0}, b));
        CHECK(!assign_diy_pad(s, {DiyPadKind::Bot, 0, 1}, b));
        s.bot_keys[0] = SDL_SCANCODE_7;
        clear_diy_bot(s, 0, true); CHECK_EQ(s.bot_keys[0], SDL_SCANCODE_7); CHECK_EQ(s.bot_buttons[0], 0);
        s.bot_buttons[0] = b; clear_diy_bot(s, 0, false); CHECK_EQ(s.bot_keys[0], 0); CHECK_EQ(s.bot_buttons[0], b);
    }
    // Guide and Esc still cancel the original Controls capture; they must not write a binding.
    for (const auto kind : {DiyPadKind::Action, DiyPadKind::Voice}) {
        for (bool guide : {false, true}) {
            auto s = empty();
            const DiyPadTarget target{kind, 0, kind == DiyPadKind::Action ? thank : 0u};
            bool changed = false;
            menu.open({"Controls", "", {}});
            capture_diy_pad(menu, s, target, SDL_GetGamepadID(p1), "Press input", [&] { changed = true; });
            SDL_Event cancel{};
            if (guide) {
                cancel.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
                cancel.gbutton.which = SDL_GetGamepadID(p1);
                cancel.gbutton.button = SDL_GAMEPAD_BUTTON_GUIDE;
            } else {
                cancel.type = SDL_EVENT_KEY_DOWN;
                cancel.key.scancode = SDL_SCANCODE_ESCAPE;
            }
            menu.handle_event(cancel);
            CHECK(!menu.capturing()); CHECK(!changed); CHECK_EQ(saved_code(s, target), 0);
            menu.close();
        }
    }
    // Original permanent shortcuts remain occupied; no original code or runtime behavior is removed.
    for (const auto button : {SDL_GAMEPAD_BUTTON_GUIDE, SDL_GAMEPAD_BUTTON_TOUCHPAD}) {
        auto s = empty(); CHECK_EQ(diy_pad_occupied(s, {DiyPadKind::Action, 0, thank}, pad_button(button)), "Menu");
    }
    menu.shutdown(); SDL_ReleaseWindowFromGPUDevice(device, window); SDL_DestroyWindow(window); SDL_DestroyGPUDevice(device);
    for (auto* pad : {p1, p2}) { const auto id = SDL_GetGamepadID(pad); SDL_CloseGamepad(pad); SDL_DetachVirtualJoystick(id); }
    SDL_Quit(); fs::remove_all(folder);
    std::cout << "Menu capture, physical source, save, new-process reload and held-input cases: " << cases << '\n';
    return test::failures() ? 1 : 0;
}
