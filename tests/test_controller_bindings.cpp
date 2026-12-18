#include "settings.hpp"
#include "test.hpp"

#include <chrono>

int main() {
    using namespace tools;
    namespace fs = std::filesystem;
    using A = Action;
    constexpr auto lightning = static_cast<std::size_t>(A::Lightning);
    constexpr auto sword = static_cast<std::size_t>(A::Sword);
    constexpr auto jump = static_cast<std::size_t>(A::Jump);
    constexpr int rb = pad_button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    constexpr int lb = pad_button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    constexpr int stick_press = pad_button(SDL_GAMEPAD_BUTTON_RIGHT_STICK);
    constexpr auto screenshot = static_cast<std::size_t>(Hotkey::Screenshot);

    const auto tag = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto folder = fs::temp_directory_path() / ("spikeout-controller-bindings-" + std::to_string(tag));
    if (!fs::create_directory(folder)) return 2;
    const auto file = folder / "settings.ini";
    auto settings = load_settings(file);
    const auto keyboard = settings.keys;
    const auto keyboard_hotkeys = settings.hotkey_keys;
    constexpr std::array<SDL_GamepadButton, 10> core{
        SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN,
        SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_WEST,
        SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_NORTH};
    for (const auto& pad : settings.pad_buttons) {
        for (std::size_t a = 0; a < kActions; ++a)
            CHECK_EQ(pad[a], a < core.size() ? pad_button(core[a]) : 0);
    }
    constexpr std::array<std::array<int, 10>, 2> original_keys{{
        {SDL_SCANCODE_5, SDL_SCANCODE_1, SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT,
         SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_C, SDL_SCANCODE_V},
        {SDL_SCANCODE_6, SDL_SCANCODE_2, SDL_SCANCODE_I, SDL_SCANCODE_K, SDL_SCANCODE_J, SDL_SCANCODE_L,
         SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_D, SDL_SCANCODE_F}}};
    for (std::size_t player = 0; player < settings.keys.size(); ++player)
        for (std::size_t a = 0; a < kActions; ++a)
            CHECK_EQ(settings.keys[player][a], a < core.size() ? original_keys[player][a] : 0);
    CHECK_EQ(settings.pad_menu_button, 0);
    CHECK_EQ(settings.voice_button, 0);
    CHECK_EQ(settings.voice_key, 0);
    CHECK(std::all_of(settings.bot_keys.begin(), settings.bot_keys.end(), [](int code) { return code == 0; }));
    CHECK(std::all_of(settings.hotkey_pads.begin(), settings.hotkey_pads.end(), [](int code) { return code == 0; }));
    CHECK(std::all_of(settings.bot_buttons.begin(), settings.bot_buttons.end(), [](int code) { return code == 0; }));

    // Preserve saved bindings even without the former migration revision markers.
    {
        std::ofstream old(file);
        old << "p1_pad_lightning = " << rb << '\n'
            << "p2_pad_lightning = " << lb << '\n'
            << "voice_button = " << stick_press << '\n'
            << "voice_key = " << SDL_SCANCODE_F4 << '\n'
            << "bot_key_0 = " << SDL_SCANCODE_7 << '\n'
            << "bot_key_4 = " << SDL_SCANCODE_5 << '\n'
            << "hotkey_pad_screenshot = " << lb << '\n';
    }
    settings = load_settings(file);
    CHECK_EQ(settings.pad_buttons[0][lightning], rb);
    CHECK_EQ(settings.pad_buttons[1][lightning], lb);
    CHECK_EQ(settings.voice_button, stick_press);
    CHECK_EQ(settings.hotkey_pads[screenshot], lb);
    CHECK(settings.keys == keyboard);
    CHECK(settings.hotkey_keys == keyboard_hotkeys);
    CHECK_EQ(settings.voice_key, SDL_SCANCODE_F4);
    CHECK_EQ(settings.bot_keys[0], SDL_SCANCODE_7);
    CHECK_EQ(settings.bot_keys[4], SDL_SCANCODE_5);
    CHECK(save_settings(file, settings));
    settings = load_settings(file);
    CHECK_EQ(settings.voice_key, SDL_SCANCODE_F4);
    CHECK_EQ(settings.voice_button, stick_press);
    CHECK_EQ(settings.pad_buttons[0][lightning], rb);
    CHECK_EQ(settings.bot_keys[0], SDL_SCANCODE_7);
    CHECK_EQ(settings.bot_keys[4], SDL_SCANCODE_5);
    settings.pad_buttons[0][lightning] = 0;
    CHECK(menu_button_allowed(settings, rb));

    CHECK(SDL_Init(SDL_INIT_GAMEPAD));
    const auto attach_pad = [] {
        SDL_VirtualJoystickDesc spec;
        SDL_INIT_INTERFACE(&spec);
        spec.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        spec.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        spec.name = "Bindings test controller";
        return SDL_AttachVirtualJoystick(&spec);
    };
    const auto first = attach_pad();
    auto* p1 = SDL_OpenGamepad(first);
    CHECK(p1);
    const auto second = attach_pad();
    auto* p2 = SDL_OpenGamepad(second);
    CHECK(p2);
    if (!p1 || !p2) {
        SDL_Quit();
        fs::remove_all(folder);
        return 2;
    }
    std::vector<SDL_Gamepad*> connected{p1};
    const auto pads = [&] { return assign_player_pads(connected, settings.pads, {}); };
    settings.pad_buttons[1][sword] = rb;
    settings.pad_menu_button = rb;
    CHECK(pad_shortcut_available(settings, pads(), first, rb));
    CHECK(pad_shortcut_available(settings, pads(), first, lb));
    CHECK(!pad_shortcut_available(settings, pads(), second, rb));

    connected.push_back(p2);
    CHECK(pad_shortcut_available(settings, pads(), first, rb));
    CHECK(pad_shortcut_available(settings, pads(), first, lb));
    CHECK(!pad_shortcut_available(settings, pads(), second, rb));
    CHECK(!pad_shortcut_available(settings, pads(), second, lb));
    // Drive the same code from each SDL joystick and verify its physical source.
    for (auto* pad : connected) {
        auto* joy = SDL_GetGamepadJoystick(pad);
        CHECK(SDL_SetJoystickVirtualButton(joy, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true));
        CHECK(SDL_SetJoystickVirtualButton(joy, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true));
        SDL_UpdateJoysticks();
        CHECK(SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER));
        CHECK(SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER));
        CHECK_EQ(pad_shortcut_available(settings, pads(), SDL_GetGamepadID(pad), rb), pad == p1);
        CHECK_EQ(pad_shortcut_available(settings, pads(), SDL_GetGamepadID(pad), lb), pad == p1);
    }
    CHECK_EQ(pad_game_action(settings, 1, rb), sword);
    CHECK_EQ(pad_game_action(settings, 1, lb), lightning);
    CHECK_EQ(pad_game_action(settings, 0, pad_button(SDL_GAMEPAD_BUTTON_EAST)), jump);
    CHECK(!pad_shortcut_available(settings, pads(), first, pad_button(SDL_GAMEPAD_BUTTON_EAST)));

    // Selecting the other physical pad works even when the two share a model GUID.
    CHECK(pad_guid(p1) == pad_guid(p2));
    const auto swapped = assign_player_pads(connected, settings.pads, {second, 0});
    CHECK_EQ(pad_player(swapped, second), 0u);
    CHECK_EQ(pad_player(swapped, first), 1u);

    connected.pop_back();
    CHECK(SDL_DetachVirtualJoystick(second));
    SDL_CloseGamepad(p2);
    CHECK(pad_shortcut_available(settings, pads(), first, rb));
    CHECK(!pad_shortcut_available(settings, pads(), second, lb));
    const auto reconnected = attach_pad();
    p2 = SDL_OpenGamepad(reconnected);
    CHECK(p2);
    if (p2) connected.push_back(p2);
    CHECK(!pad_shortcut_available(settings, pads(), reconnected, rb));
    CHECK(!pad_shortcut_available(settings, pads(), reconnected, lb));

    settings.voice_button = stick_press;
    settings.pad_buttons[0][lightning] = pad_button(SDL_GAMEPAD_BUTTON_MISC1);
    CHECK(save_settings(file, settings));
    settings = load_settings(file);
    CHECK_EQ(settings.voice_button, stick_press);
    CHECK_EQ(settings.pad_menu_button, rb);
    CHECK_EQ(settings.hotkey_pads[screenshot], lb);
    CHECK_EQ(settings.pad_buttons[0][lightning], pad_button(SDL_GAMEPAD_BUTTON_MISC1));
    CHECK_EQ(settings.pad_buttons[1][sword], rb);
    CHECK(pad_shortcut_available(settings, pads(), first, rb));
    CHECK(!pad_shortcut_available(settings, pads(), reconnected, rb));

    // An old default chosen explicitly in this build survives reload.
    settings.pad_buttons[1][sword] = 0;
    settings.pad_buttons[1][lightning] = rb;
    CHECK(save_settings(file, settings));
    CHECK_EQ(load_settings(file).pad_buttons[1][lightning], rb);

    if (p2) SDL_CloseGamepad(p2);
    SDL_CloseGamepad(p1);
    SDL_DetachVirtualJoystick(reconnected);
    SDL_DetachVirtualJoystick(first);
    SDL_Quit();
    fs::remove_all(folder);
    return test::failures() ? 1 : 0;
}
