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

    const auto folder = std::filesystem::temp_directory_path() /
        ("spikeout-bindings-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(folder);
    const auto file = folder / "settings.ini";
    CHECK(save_settings(file, s));
    CHECK_EQ(settings_text(load_settings(file)), settings_text(s));
    std::filesystem::remove_all(folder);

    menu.shutdown();
    SDL_ReleaseWindowFromGPUDevice(gpu, window);
    SDL_DestroyWindow(window);
    SDL_DestroyGPUDevice(gpu);
    SDL_Quit();
    return test::failures() ? 1 : 0;
}
