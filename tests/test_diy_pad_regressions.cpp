#include "diy_pad_bindings.hpp"
#include "ui/menu.hpp"
#include "test.hpp"
#include <chrono>
#include <iostream>
using namespace tools;
namespace fs = std::filesystem;
constexpr auto sword = static_cast<std::size_t>(Action::Sword);
constexpr auto thank = static_cast<std::size_t>(Action::ThankYou);
static Settings empty() { Settings s; for (auto& b : s.pad_buttons) b.fill(0); return s; }
int main(int argc, char** argv) {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (argc == 5 && (std::string_view(argv[1]) == "--reload" || std::string_view(argv[1]) == "--reload-voice" || std::string_view(argv[1]) == "--reload-bot")) {
        const bool voice = std::string_view(argv[1]) == "--reload-voice";
        const bool bot = std::string_view(argv[1]) == "--reload-bot";
        CHECK(SDL_Init(SDL_INIT_GAMEPAD));
        const auto loaded = load_settings(argv[2]);
        const auto player = static_cast<std::size_t>(std::atoi(argv[3]));
        const int code = std::atoi(argv[4]);
        CHECK_EQ(bot ? loaded.bot_buttons[0] : voice ? loaded.voice_button : loaded.pad_buttons[player][sword], code);
        if (voice) CHECK_EQ(loaded.voice_pad_player, static_cast<int>(player));
        SDL_VirtualJoystickDesc desc; SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD; desc.name = "Reloaded regression binding";
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT; desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        auto* pad = SDL_OpenGamepad(SDL_AttachVirtualJoystick(&desc)); CHECK(pad);
        if (!pad) return 2;
        auto* joy = SDL_GetGamepadJoystick(pad);
        if (code < kPadAxis) CHECK(SDL_SetJoystickVirtualButton(joy, code - 1, true));
        else CHECK(SDL_SetJoystickVirtualAxis(joy, (code - kPadAxis) / 2, (code - kPadAxis) % 2 ? 32767 : -32768));
        SDL_UpdateJoysticks();
        CHECK(diy_pad_active(loaded, {bot ? DiyPadKind::Bot : voice ? DiyPadKind::Voice : DiyPadKind::Action, player, (voice || bot) ? 0u : sword}, pad, code));
        const auto id = SDL_GetGamepadID(pad); SDL_CloseGamepad(pad); SDL_DetachVirtualJoystick(id); SDL_Quit();
        return test::failures() ? 1 : 0;
    }
    CHECK(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD));
    std::array<SDL_Gamepad*, 2> pads{};
    for (auto& pad : pads) {
        SDL_VirtualJoystickDesc desc; SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD; desc.name = "DIY event regression";
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT; desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        pad = SDL_OpenGamepad(SDL_AttachVirtualJoystick(&desc)); CHECK(pad);
    }
    if (!pads[0] || !pads[1]) return 2;
    auto* gpu = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB | SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL, false, nullptr);
    auto* window = SDL_CreateWindow("DIY regression menu", 800, 600, SDL_WINDOW_HIDDEN);
    CHECK(gpu); CHECK(window); if (!gpu || !window) return 2;
    CHECK(SDL_ClaimWindowForGPUDevice(gpu, window));
    ui::Menu menu; CHECK(menu.init(gpu, window));
    const auto folder = fs::temp_directory_path() / ("spikeout-diy-regression-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(folder); const auto file = folder / "settings.ini";
    const auto restart = [&](std::size_t player, int code, bool voice = false, bool bot = false) {
        const std::string exe = fs::absolute(argv[0]).string(), path = file.string();
        const std::string role = std::to_string(player), input = std::to_string(code);
        const char* args[]{exe.c_str(), bot ? "--reload-bot" : voice ? "--reload-voice" : "--reload", path.c_str(), role.c_str(), input.c_str(), nullptr};
        auto* process = SDL_CreateProcess(args, true); CHECK(process); if (!process) return;
        int exit_code = -1; CHECK(SDL_WaitProcess(process, true, &exit_code)); CHECK_EQ(exit_code, 0); SDL_DestroyProcess(process);
    };
    Settings s = empty(); DiyBotEvents events; int fired = 0; bool enabled = true;
    const auto route = [&](const SDL_Event& event) {
        const auto presses = events.observe(s, pads[0], event);
        if (menu.handle_event(event)) return; // The original menu must retain the consumed input.
        dispatch_diy_bot(s, pads[0], presses, enabled && !menu.is_open(), [&](std::size_t i) {
            CHECK_EQ(i, 0u); ++fired; return true;
        });
    };
    const auto drain = [&] { SDL_Event event; while (SDL_PollEvent(&event)) route(event); };
    const auto set = [&](SDL_Gamepad* pad, int code, bool down) {
        auto* joy = SDL_GetGamepadJoystick(pad);
        if (code < kPadAxis) CHECK(SDL_SetJoystickVirtualButton(joy, code - 1, down));
        else {
            const int axis = (code - kPadAxis) / 2;
            const int neutral = axis >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? -32768 : 0;
            CHECK(SDL_SetJoystickVirtualAxis(joy, axis, down ? ((code-kPadAxis)%2 ? 32767 : -32768) : neutral));
        }
        SDL_UpdateJoysticks();
    };
    const auto reset = [&] {
        menu.close(); s = empty(); events = {}; enabled = false;
        for (auto* pad : pads) {
            auto* joy = SDL_GetGamepadJoystick(pad);
            for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b) SDL_SetJoystickVirtualButton(joy, b, false);
            for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; ++a) SDL_SetJoystickVirtualAxis(joy, a, a >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? -32768 : 0);
        }
        SDL_UpdateJoysticks(); drain(); events = {}; events.synchronize({pads[0], pads[1]}, pads[0]); fired = 0; enabled = true;
    };
    int short_cases = 0;
    // Every assignable button: down+up before processing any queued events must still fire once.
    for (int code = 1; code <= SDL_GAMEPAD_BUTTON_COUNT; ++code) {
        if (code == pad_button(SDL_GAMEPAD_BUTTON_GUIDE) || code == pad_button(SDL_GAMEPAD_BUTTON_TOUCHPAD)) continue;
        reset(); CHECK(assign_diy_pad(s, {DiyPadKind::Bot, 0, 0}, code));
        for (int tap = 0; tap < 3; ++tap) {
            set(pads[0], code, true); set(pads[0], code, false); drain(); CHECK_EQ(fired, tap + 1);
        }
        set(pads[0], code, true); drain(); CHECK_EQ(fired, 4);
        drain(); drain(); CHECK_EQ(fired, 4);
        set(pads[0], code, false); drain(); set(pads[1], code, true); set(pads[1], code, false); drain(); CHECK_EQ(fired, 4);
        ++short_cases;
    }
    // Axis pulses also keep both edges even when their current state is neutral by dispatch time.
    for (const int code : {pad_axis(SDL_GAMEPAD_AXIS_RIGHTX, true), pad_axis(SDL_GAMEPAD_AXIS_RIGHTY, false),
        pad_axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, true), pad_axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, true)}) {
        reset(); CHECK(assign_diy_pad(s, {DiyPadKind::Bot, 0, 0}, code));
        set(pads[0], code, true); set(pads[0], code, false); drain(); CHECK_EQ(fired, 1); ++short_cases;
    }
    // B returns from the root; A confirms an item which resumes play. Neither may send a Bot command.
    for (const auto button : {SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH}) {
        reset(); const int code = pad_button(button); CHECK(assign_diy_pad(s, {DiyPadKind::Bot, 0, 0}, code));
        ui::MenuPage page{"Review", "", {}};
        page.items.push_back({"Resume", "", {}, {}, [&] { menu.close(); }});
        menu.open(std::move(page)); set(pads[0], code, true); drain();
        CHECK(!menu.is_open()); CHECK_EQ(fired, 0);
        drain(); CHECK_EQ(fired, 0); set(pads[0], code, false); drain();
        set(pads[0], code, true); set(pads[0], code, false); drain(); CHECK_EQ(fired, 1);
    }
    // An axis held in a menu stays latched until it is released, even when B closes the menu.
    reset(); const int rx = pad_axis(SDL_GAMEPAD_AXIS_RIGHTX, true);
    CHECK(assign_diy_pad(s, {DiyPadKind::Bot, 0, 0}, rx)); menu.open({"Review", "", {}});
    set(pads[0], rx, true); drain(); CHECK_EQ(fired, 0);
    set(pads[0], pad_button(SDL_GAMEPAD_BUTTON_EAST), true); drain(); CHECK(!menu.is_open()); CHECK_EQ(fired, 0);
    set(pads[0], rx, true); drain(); CHECK_EQ(fired, 0);
    set(pads[0], rx, false); drain(); set(pads[0], rx, true); drain(); CHECK_EQ(fired, 1);
    // Back+Start remains the original menu shortcut rather than a second Bot command.
    reset(); const int back = pad_button(SDL_GAMEPAD_BUTTON_BACK), start = pad_button(SDL_GAMEPAD_BUTTON_START);
    CHECK(assign_diy_pad(s, {DiyPadKind::Bot, 0, 0}, back));
    set(pads[0], back, true); set(pads[0], start, true); drain(); CHECK_EQ(fired, 0);
    set(pads[0], back, false); set(pads[0], start, false); drain();
    set(pads[0], back, true); set(pads[0], back, false); drain(); CHECK_EQ(fired, 1);
    // Disabled contexts observe releases but cannot defer a press into a later enabled context.
    reset(); const int rb = pad_button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    CHECK(assign_diy_pad(s, {DiyPadKind::Bot, 0, 0}, rb)); enabled = false; set(pads[0], rb, true); drain();
    enabled = true; drain(); CHECK_EQ(fired, 0); set(pads[0], rb, false); drain(); set(pads[0], rb, true); drain(); CHECK_EQ(fired, 1);

    // R2: old overlaps survive a real file round-trip. Existing game actions retain the original priority.
    for (std::size_t player = 0; player < 2; ++player) {
        for (int overlap = 0; overlap < 4; ++overlap) {
            reset(); const DiyPadTarget target{DiyPadKind::Action, player, sword}; CHECK(assign_diy_pad(s, target, rb));
            if (overlap == 0) s.hotkey_pads[static_cast<std::size_t>(Hotkey::Screenshot)] = rb;
            if (overlap == 1) s.pad_menu_button = rb;
            if (overlap == 2) { s.voice_button = rb; s.voice_pad_player = static_cast<int>(player); }
            if (overlap == 3 && player == 0) s.bot_buttons[0] = rb;
            CHECK(save_settings(file, s)); s = load_settings(file); restart(player, rb);
            set(pads[player], rb, true); drain();
            CHECK(diy_pad_active(s, target, pads[player], rb));
            CHECK(!pad_shortcut_available(s, pads, SDL_GetGamepadID(pads[player]), rb));
            CHECK(assign_diy_pad(s, target, rb));
            CHECK_EQ(s.pad_buttons[player][sword], rb);
        }
    }
    reset(); s.hotkey_pads[static_cast<std::size_t>(Hotkey::Screenshot)] = rb;
    CHECK(!assign_diy_pad(s, {DiyPadKind::Action, 0, sword}, rb)); // A new binding still respects an actually active shortcut.

    // Historical voice-vs-Bot duplicates must not mutually disable both functions either.
    reset(); s.voice_button = rb; s.bot_buttons[0] = rb;
    CHECK(save_settings(file, s)); s = load_settings(file); restart(0, rb, true);
    set(pads[0], rb, true); drain();
    CHECK(diy_pad_active(s, {DiyPadKind::Voice, 0}, pads[0], rb)); CHECK_EQ(fired, 0);
    CHECK(assign_diy_pad(s, {DiyPadKind::Voice, 0}, rb));
    CHECK(assign_diy_pad(s, {DiyPadKind::Voice, 0}, 0));
    set(pads[0], rb, false); drain(); set(pads[0], rb, true); drain(); CHECK_EQ(fired, 1);
    reset(); CHECK(assign_diy_pad(s, {DiyPadKind::Voice, 1}, rb)); CHECK(assign_diy_pad(s, {DiyPadKind::Bot, 0, 0}, rb));
    CHECK(save_settings(file, s)); s = load_settings(file); restart(1, rb, true);
    set(pads[1], rb, true); drain(); CHECK_EQ(fired, 0);
    CHECK(diy_pad_active(s, {DiyPadKind::Voice, 1}, pads[1], rb));
    set(pads[0], rb, true); drain(); CHECK_EQ(fired, 1);

    // The old Bot event handler selected the first matching saved command, rather than disabling both duplicates.
    reset(); s.bot_buttons[0] = rb; s.bot_buttons[1] = rb;
    CHECK(save_settings(file, s)); s = load_settings(file); restart(0, rb, false, true);
    set(pads[0], rb, true); drain(); CHECK_EQ(fired, 1);
    CHECK(assign_diy_pad(s, {DiyPadKind::Bot, 0, 0}, rb));
    CHECK(!assign_diy_pad(s, {DiyPadKind::Bot, 0, 2}, rb));
    CHECK(assign_diy_pad(s, {DiyPadKind::Bot, 0, 0}, 0));
    CHECK(diy_pad_occupied(s, {DiyPadKind::Bot, 0, 1}, rb).empty());

    // R3: reject rebind/clear before any state or saved value changes; then permit it once the dependent key is freed.
    for (std::size_t player = 0; player < 2; ++player) {
        for (const auto dependent : {DiyPadKind::Action, DiyPadKind::Voice, DiyPadKind::Bot}) {
            if (dependent == DiyPadKind::Bot && player != 0) continue;
            reset(); const int lx = pad_axis(SDL_GAMEPAD_AXIS_LEFTX, false), ly = pad_axis(SDL_GAMEPAD_AXIS_LEFTY, true);
            const DiyPadTarget source{DiyPadKind::Action, player, sword};
            const DiyPadTarget other{dependent, player, dependent == DiyPadKind::Action ? thank : 0u};
            CHECK(assign_diy_pad(s, source, lx)); CHECK(assign_diy_pad(s, other, ly));
            CHECK(save_settings(file, s)); s = load_settings(file); const auto before = settings_text(s);
            for (const int proposed : {rb, 0}) {
                const auto issue = diy_pad_assignment_issue(s, source, proposed);
                CHECK(static_cast<bool>(issue)); CHECK_EQ(issue.consequence, "Movement");
                CHECK(!assign_diy_pad(s, source, proposed)); CHECK_EQ(settings_text(s), before);
                CHECK(save_settings(file, s)); CHECK_EQ(settings_text(load_settings(file)), before); restart(player, lx);
            }
            // Actual Menu capture also refuses the transaction and keeps capturing for another choice.
            bool changed = false; menu.open({"Controls", "", {}});
            capture_diy_pad(menu, s, source, SDL_GetGamepadID(pads[player]), "Press input", [&] { changed = true; });
            set(pads[player], rb, true); drain(); CHECK(menu.capturing()); CHECK(!changed); CHECK_EQ(settings_text(s), before);
            menu.close(); set(pads[player], rb, false); drain();
            // A different left-stick half does not restore automatic movement and must remain a legal edit.
            const int opposite = pad_axis(SDL_GAMEPAD_AXIS_LEFTX, true);
            CHECK(assign_diy_pad(s, source, opposite)); CHECK(save_settings(file, s)); restart(player, opposite);
            set(pads[player], ly, true); drain(); CHECK(diy_pad_active(s, other, pads[player], ly));
            set(pads[player], ly, false); drain(); CHECK(assign_diy_pad(s, source, lx));
            CHECK(assign_diy_pad(s, other, 0)); CHECK(assign_diy_pad(s, source, rb));
            CHECK(save_settings(file, s)); CHECK_EQ(load_settings(file).pad_buttons[player][sword], rb); restart(player, rb);
            set(pads[player], rb, true); drain(); CHECK(diy_pad_active(s, source, pads[player], rb));
        }
    }
    // Other-controller conflicts and pre-existing invalid entries must not block a legal edit on this controller.
    reset(); s.pad_buttons[1][thank] = pad_axis(SDL_GAMEPAD_AXIS_LEFTY, true);
    CHECK(assign_diy_pad(s, {DiyPadKind::Action, 0, sword}, rb));
    s.pad_buttons[0][thank] = pad_axis(SDL_GAMEPAD_AXIS_LEFTY, true); // Old inactive movement overlap.
    CHECK(assign_diy_pad(s, {DiyPadKind::Action, 0, static_cast<std::size_t>(Action::Lightning)}, pad_button(SDL_GAMEPAD_BUTTON_WEST)));

    menu.shutdown(); SDL_ReleaseWindowFromGPUDevice(gpu, window); SDL_DestroyWindow(window); SDL_DestroyGPUDevice(gpu);
    for (auto* pad : pads) { const auto id = SDL_GetGamepadID(pad); SDL_CloseGamepad(pad); SDL_DetachVirtualJoystick(id); }
    SDL_Quit(); fs::remove_all(folder);
    std::cout << "Four regressions: short input families=" << short_cases << "; menu B/A, held/disabled transitions, saved overlaps, transactional rebind/clear and P1/P2 isolation checked.\n";
    return test::failures() ? 1 : 0;
}
