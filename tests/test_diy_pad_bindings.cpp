#include "input_binding.hpp"
#include "test.hpp"
#include <chrono>
#include <iostream>

int main() {
    using namespace tools;
    CHECK(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD));
    const auto gpu = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB, false, nullptr);
    const auto window = SDL_CreateWindow("Binding confirmation test", 800, 600, SDL_WINDOW_HIDDEN);
    CHECK(gpu && window); if (!gpu || !window) return 2;
    CHECK(SDL_ClaimWindowForGPUDevice(gpu, window));
    ui::Menu menu;
    CHECK(menu.init(gpu, window));

    Settings s;
    const int up = pad_button(SDL_GAMEPAD_BUTTON_DPAD_UP);
    const Binding move{BindingKind::action, true, 0, static_cast<std::size_t>(Action::Up)};
    const Binding other_player{BindingKind::action, true, 1, move.index};
    const Binding thank{BindingKind::action, true, 0, static_cast<std::size_t>(Action::ThankYou)};
    const auto send_key = [&](SDL_Scancode scan) {
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN;
        e.key.scancode = scan;
        CHECK(menu.handle_event(e));
    };

    menu.open({"Controls", "", {{"Thank you", "", {}, {}, [] {}}}});
    const auto owners = binding_owners(s, thank, up);
    CHECK(owners == std::vector<Binding>{move});
    int writes = 0;
    const auto show = [&] {
        // Use the same original capture callback and confirmation page as the game.
        menu.capture("Press a button", [&](const SDL_Event& e) {
            if (binding_input(e, 42) != up) return false;
            confirm_binding(menu, "D-pad up", thank, owners, [&] {
                if (const auto next = binding_change(s, thank, up, owners)) {
                    s = *next;
                    ++writes;
                }
            });
            return true;
        });
        SDL_Event e{};
        e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        e.gbutton.which = 42;
        e.gbutton.button = SDL_GAMEPAD_BUTTON_DPAD_UP;
        CHECK(menu.handle_event(e));
        CHECK(!menu.capturing());
        CHECK_EQ(menu.top_name(), "Replace binding?");
    };
    show();
    CHECK_EQ(writes, 0);
    send_key(SDL_SCANCODE_RETURN); // Default Cancel.
    CHECK_EQ(menu.top_name(), "Controls");
    CHECK_EQ(binding_value(s, move), up);
    CHECK_EQ(binding_value(s, thank), 0);
    show();
    send_key(SDL_SCANCODE_DOWN);
    send_key(SDL_SCANCODE_RETURN);
    CHECK_EQ(writes, 1);
    CHECK_EQ(binding_value(s, move), 0);
    CHECK_EQ(binding_value(s, thank), up);
    CHECK_EQ(binding_value(s, other_player), up);
    CHECK(!binding_change(s, thank, up, owners)); // Stale confirmation can't clear something else.
    CHECK(!binding_change(s, thank, pad_button(SDL_GAMEPAD_BUTTON_GUIDE), {}));

    // A legacy duplicate must list the complete set; only approval of every owner transfers the input.
    const Binding voice{BindingKind::voice, true, 0};
    const Binding bot{BindingKind::bot, true, 0, 2};
    s.voice_button = up;
    s.bot_buttons[2] = up;
    CHECK(!binding_change(s, move, up, {}));
    const auto conflicting = binding_owners(s, move, up);
    CHECK(conflicting == (std::vector<Binding>{thank, voice, bot}));
    const auto next = binding_change(s, move, up, conflicting);
    CHECK(next); if (next) s = *next;
    CHECK_EQ(binding_value(s, move), up);
    CHECK_EQ(binding_value(s, other_player), up);
    CHECK_EQ(binding_value(s, thank), 0);
    CHECK_EQ(binding_value(s, voice), 0);
    CHECK_EQ(binding_value(s, bot), 0);

    // Keyboard shares one physical device across both players.
    const Binding key_action{BindingKind::action, false, 1, static_cast<std::size_t>(Action::Jump)};
    const Binding key_bot{BindingKind::bot, false, 0, 2};
    write_binding(s, key_action, SDL_SCANCODE_Q);
    const auto keys = binding_owners(s, key_bot, SDL_SCANCODE_Q);
    CHECK(keys == std::vector<Binding>{key_action});
    const auto keyboard_next = binding_change(s, key_bot, SDL_SCANCODE_Q, keys);
    CHECK(keyboard_next); if (keyboard_next) s = *keyboard_next;
    CHECK_EQ(binding_value(s, key_action), 0);
    CHECK_EQ(binding_value(s, key_bot), SDL_SCANCODE_Q);
    CHECK(!binding_change(s, key_bot, SDL_SCANCODE_ESCAPE, {}));

    // Original defaults regain the direction, but only the confirmed DIY
    // controller binding is lost. Another controller and keyboard stay intact.
    s = Settings::defaults();
    binding_value(s, move) = 0;
    const Binding fight_pad{BindingKind::bot, true, 0, 2};
    const Binding voice_p2{BindingKind::voice, true, 1};
    const int rb = pad_button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    write_binding(s, fight_pad, up);
    write_binding(s, key_bot, SDL_SCANCODE_Q);
    write_binding(s, voice_p2, up);
    auto reset = original_binding_defaults(s, true, 0);
    const auto displaced = displaced_diy_bindings(s, reset, true, 0, true);
    CHECK(displaced == std::vector<Binding>{fight_pad});
    CHECK_EQ(binding_value(s, move), 0);
    CHECK_EQ(binding_value(reset, move), up);
    CHECK_EQ(binding_value(reset, fight_pad), up);
    const auto confirm_reset = [&] {
        confirm_binding_change(menu, "Restoring defaults will clear: " + binding_labels(menu, displaced), [&] {
            for (const auto slot : displaced) write_binding(reset, slot, 0);
            s = reset;
        });
    };
    confirm_reset();
    send_key(SDL_SCANCODE_RETURN);
    CHECK_EQ(binding_value(s, move), 0);
    CHECK_EQ(binding_value(s, fight_pad), up);
    confirm_reset();
    send_key(SDL_SCANCODE_DOWN);
    send_key(SDL_SCANCODE_RETURN);
    CHECK_EQ(binding_value(s, move), up);
    CHECK_EQ(binding_value(s, fight_pad), 0);
    CHECK_EQ(binding_value(s, key_bot), SDL_SCANCODE_Q);
    CHECK_EQ(binding_value(s, voice_p2), up);
    CHECK_EQ(binding_value(s, other_player), up);

    const Binding beat{BindingKind::action, true, 0, static_cast<std::size_t>(Action::Beat)};
    const Binding voice_p1{BindingKind::voice, true, 0};
    const int stick_up = pad_axis(SDL_GAMEPAD_AXIS_LEFTY, false);
    const int stick_left = pad_axis(SDL_GAMEPAD_AXIS_LEFTX, false);
    CHECK(automatic_left_stick(s, 0));
    for (const auto slot : {thank, fight_pad, voice_p1})
        CHECK(!binding_change(s, slot, stick_up, {}));
    CHECK(binding_change(s, beat, stick_left, {}));
    write_binding(s, beat, stick_left);
    CHECK(!automatic_left_stick(s, 0));
    for (const auto slot : {thank, fight_pad, voice_p1})
        CHECK(binding_change(s, slot, stick_up, {}));
    write_binding(s, thank, stick_up);
    write_binding(s, fight_pad, pad_axis(SDL_GAMEPAD_AXIS_LEFTY, true));
    auto cleared = s;
    write_binding(cleared, beat, rb);
    CHECK((displaced_diy_bindings(s, cleared, true, 0, false) == std::vector<Binding>{thank, fight_pad}));
    CHECK(displaced_diy_bindings(s, cleared, true, 1, false).empty());
    CHECK_EQ(binding_value(s, thank), stick_up);
    for (const auto slot : {key_bot, Binding{BindingKind::voice, false},
                           Binding{BindingKind::action, false, 0, thank.index}}) {
        CHECK(!binding_change(s, slot, SDL_SCANCODE_TAB, {}));
        CHECK(!fixed_diy_input(s, slot, SDL_SCANCODE_TAB).empty());
    }
    const Binding jump_key{BindingKind::action, false, 0, static_cast<std::size_t>(Action::Jump)};
    CHECK(binding_change(s, jump_key, SDL_SCANCODE_TAB, {}));
    reset = original_binding_defaults(s, true, 0);
    const auto stick_displaced = displaced_diy_bindings(s, reset, true, 0, true);
    CHECK((stick_displaced == std::vector<Binding>{thank, fight_pad}));
    for (const auto slot : stick_displaced) write_binding(reset, slot, 0);
    s = reset;
    CHECK(automatic_left_stick(s, 0));
    CHECK_EQ(binding_value(s, thank), 0);
    CHECK_EQ(binding_value(s, fight_pad), 0);
    CHECK_EQ(binding_value(s, key_bot), SDL_SCANCODE_Q);
    CHECK_EQ(binding_value(s, voice_p2), up);

    // An actual confirmation remains open when the preferred SDL device
    // appears. The reviewed fallback is still connected but no longer P1.
    SDL_VirtualJoystickDesc virtual_pad;
    SDL_INIT_INTERFACE(&virtual_pad);
    virtual_pad.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    virtual_pad.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    const auto fallback_id = SDL_AttachVirtualJoystick(&virtual_pad);
    auto* fallback = SDL_OpenGamepad(fallback_id);
    CHECK(fallback);
    if (fallback) {
        const auto preferred_id = SDL_AttachVirtualJoystick(&virtual_pad);
        auto* preferred = SDL_OpenGamepad(preferred_id);
        CHECK(preferred);
        if (preferred) {
            std::vector<SDL_Gamepad*> connected{fallback};
            const std::array<SDL_JoystickID, 2> selected{preferred_id, 0};
            const auto reviewed = assign_player_pads(connected, {}, selected);
            CHECK(binding_controller_current(reviewed, 0, fallback_id));
            const auto previously_saved = settings_text(s);
            const auto accept = [&](SDL_JoystickID id) {
                if (!binding_controller_current(assign_player_pads(connected, {}, selected), 0, id)) return;
                write_binding(s, fight_pad, rb);
            };
            confirm_binding_change(menu, "Move the shoulder button?", [&] { accept(fallback_id); });
            connected.push_back(preferred);
            CHECK(SDL_GamepadConnected(fallback));
            send_key(SDL_SCANCODE_DOWN);
            send_key(SDL_SCANCODE_RETURN);
            CHECK_EQ(settings_text(s), previously_saved);
            confirm_binding_change(menu, "Move the shoulder button?", [&] { accept(preferred_id); });
            send_key(SDL_SCANCODE_DOWN);
            send_key(SDL_SCANCODE_RETURN);
            CHECK_EQ(binding_value(s, fight_pad), rb);
            const int circle = pad_button(SDL_GAMEPAD_BUTTON_EAST);
            const Binding jump{BindingKind::action, true, 0, static_cast<std::size_t>(Action::Jump)};
            const Binding ptt{BindingKind::voice, true, 0};
            write_binding(s, jump, circle);
            write_binding(s, ptt, rb);
            ControllerMappingRevisions revisions;
            const auto confirm_ptt = [&] {
                const ControllerBindingReview review(preferred, revisions.for_device(preferred_id));
                const auto owners = binding_owners(s, ptt, circle);
                confirm_binding(menu, "B", ptt, owners, [&, review, owners] {
                    if (review.current(assign_player_pads(connected, {}, selected), 0, revisions.for_device(preferred_id)))
                        if (const auto next = binding_change(s, ptt, circle, owners)) s = *next;
                });
            };
            const auto check_unchanged = [&] {
                CHECK_EQ(binding_value(s, jump), circle);
                CHECK_EQ(binding_value(s, ptt), rb);
            };
            confirm_ptt();
            check_unchanged();
            send_key(SDL_SCANCODE_RETURN); // Cancel
            check_unchanged();
            char* raw = SDL_GetGamepadMapping(preferred);
            CHECK(raw);
            if (raw) {
                const std::string original(raw);
                SDL_free(raw);
                auto mapping = original;
                const auto first = mapping.find(",a:b0,"), second = mapping.find(",b:b1,");
                CHECK(first != mapping.npos && second != mapping.npos);
                if (first != mapping.npos && second != mapping.npos) {
                    mapping[first + 4] = '1';
                    mapping[second + 4] = '0';
                    confirm_ptt();
                    CHECK(SDL_SetGamepadMapping(preferred_id, mapping.c_str()));
                    // Compare the live mapping even if SDL's notification hasn't been handled yet.
                    send_key(SDL_SCANCODE_DOWN);
                    send_key(SDL_SCANCODE_RETURN);
                    check_unchanged();
                    CHECK(SDL_SetGamepadMapping(preferred_id, original.c_str()));
                    for (SDL_Event e; SDL_PollEvent(&e);) revisions.observe(e);
                    confirm_ptt();
                    CHECK(SDL_SetGamepadMapping(preferred_id, mapping.c_str()));
                    CHECK(SDL_SetGamepadMapping(preferred_id, original.c_str()));
                    for (SDL_Event e; SDL_PollEvent(&e);) revisions.observe(e);
                    send_key(SDL_SCANCODE_DOWN);
                    send_key(SDL_SCANCODE_RETURN);
                    check_unchanged(); // Same final mapping, different revision.
                }
            }
            confirm_ptt();
            check_unchanged();
            send_key(SDL_SCANCODE_DOWN);
            send_key(SDL_SCANCODE_RETURN);
            CHECK_EQ(binding_value(s, jump), 0);
            CHECK_EQ(binding_value(s, ptt), circle);
            SDL_CloseGamepad(preferred);
        }
        if (preferred_id) SDL_DetachVirtualJoystick(preferred_id);
        SDL_CloseGamepad(fallback);
    }
    if (fallback_id) SDL_DetachVirtualJoystick(fallback_id);

    const auto folder = std::filesystem::temp_directory_path() /
        ("spikeout-bindings-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(folder);
    const auto file = folder / "settings.ini";
    CHECK(save_settings(file, s));
    CHECK_EQ(settings_text(load_settings(file)), settings_text(s));
    auto immediate = s;
    const Binding p1_jump{BindingKind::action, true, 0, static_cast<std::size_t>(Action::Jump)};
    const Binding p1_shift{BindingKind::action, true, 0, static_cast<std::size_t>(Action::Shift)};
    const int circle = pad_button(SDL_GAMEPAD_BUTTON_EAST);
    write_binding(immediate, p1_jump, 0);
    write_binding(immediate, p1_shift, circle);
    CHECK(save_binding_edit(file, immediate));
    auto reopened = load_settings(file);
    CHECK_EQ(binding_value(reopened, p1_jump), 0);
    CHECK_EQ(binding_value(reopened, p1_shift), circle);

    const auto blocked = folder / "blocked.ini";
    std::filesystem::create_directory(blocked);
    const auto marker = blocked / "preserve";
    { std::ofstream os(marker); os << "original"; }
    CHECK(!save_binding_edit(blocked, immediate));
    CHECK(std::filesystem::exists(marker));
    CHECK_EQ(settings_text(load_settings(file)), settings_text(immediate));
    for (const auto& entry : std::filesystem::directory_iterator(folder))
        CHECK(entry.path() == file || entry.path() == blocked);
    std::filesystem::remove_all(folder);

    menu.shutdown();
    SDL_ReleaseWindowFromGPUDevice(gpu, window);
    SDL_DestroyWindow(window);
    SDL_DestroyGPUDevice(gpu);
    SDL_Quit();
    return test::failures() ? 1 : 0;
}
