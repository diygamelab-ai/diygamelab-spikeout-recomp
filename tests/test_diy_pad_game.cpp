// Compile the actual frontend input path into this test without starting the game or changing its source.
#define main spikeout_frontend_main_for_test
#include SPIKEOUT_DIY_GAME_SOURCE
#undef main
#include "test.hpp"

int main() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    CHECK(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD));
    auto* event_gpu=SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_METALLIB,false,nullptr);
    auto* event_window=SDL_CreateWindow("DIY actual input routing",800,600,SDL_WINDOW_HIDDEN);
    CHECK(event_gpu && event_window); if(!event_gpu || !event_window) return 2;
    CHECK(SDL_ClaimWindowForGPUDevice(event_gpu,event_window)); ui::Menu event_menu; CHECK(event_menu.init(event_gpu,event_window));
    std::array<SDL_Gamepad*, 2> pads{};
    for (auto& pad : pads) {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.name = "Actual frontend input regression";
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        pad = SDL_OpenGamepad(SDL_AttachVirtualJoystick(&desc));
        CHECK(pad);
        if (!pad) return 2;
    }
    Shared shared;
    shared.boards = 2;
    tools::Settings s;
    for (auto& keys : s.keys) keys.fill(0);
    for (auto& buttons : s.pad_buttons) buttons.fill(0);
    const auto release = [&] {
        for (auto* pad : pads) {
            auto* joy = SDL_GetGamepadJoystick(pad);
            for (int b = 0; b < SDL_GAMEPAD_BUTTON_COUNT; ++b) SDL_SetJoystickVirtualButton(joy, b, false);
            for (int a = 0; a < SDL_GAMEPAD_AXIS_COUNT; ++a)
                SDL_SetJoystickVirtualAxis(joy, a, a >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? -32768 : 0);
        }
        SDL_UpdateJoysticks();
    };
    const auto push = [&](std::size_t player, int code) {
        auto* joy = SDL_GetGamepadJoystick(pads[player]);
        if (code < tools::kPadAxis) SDL_SetJoystickVirtualButton(joy, code - 1, true);
        else SDL_SetJoystickVirtualAxis(joy, (code - tools::kPadAxis) / 2, (code - tools::kPadAxis) % 2 ? 32767 : -32768);
        SDL_UpdateJoysticks();
    };
    int cases = 0;
    for (std::size_t player = 0; player < 2; ++player) {
        for (std::size_t a = tools::kFirstAppeal; a < tools::kActions; ++a) {
            for (const auto button : {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST,
                SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN,
                SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT}) {
                release();
                for (auto& bindings : s.pad_buttons) bindings.fill(0);
                const int code = tools::pad_button(button);
                CHECK(tools::assign_diy_pad(s, {tools::DiyPadKind::Action, player, a}, code));
                // Same number on the other controller must not prevent the DIY action.
                s.pad_buttons[1-player][static_cast<std::size_t>(tools::Action::Jump)] = code;
                push(1-player, code);
                read_inputs(shared, 0, s, pads, false, false);
                CHECK_EQ(shared.screens[player].input().appeals, 0);
                push(player, code);
                read_inputs(shared, 0, s, pads, false, false);
                const auto input = shared.screens[player].input();
                CHECK_EQ(input.appeals, 1u << (a - tools::kFirstAppeal));
                tools::AppealInput sequencer;
                bool output = false;
                for (int frame = 0; frame < 12; ++frame)
                    output |= sequencer.sample(input.controls, input.appeals, input.accepts_appeals, false) != 0xff;
                CHECK(output);
                release(); read_inputs(shared, 0, s, pads, false, false);
                CHECK_EQ(shared.screens[player].input().appeals, 0);
                ++cases;
            }
        }
    }
    // Sword and lightning still reach the actual cabinet input bytes, including trigger axes.
    for (std::size_t player = 0; player < 2; ++player) {
        for (auto& bindings : s.pad_buttons) bindings.fill(0);
        const int lt = tools::pad_axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, true);
        const int rt = tools::pad_axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, true);
        CHECK(tools::assign_diy_pad(s, {tools::DiyPadKind::Action, player, static_cast<std::size_t>(tools::Action::Sword)}, lt));
        CHECK(tools::assign_diy_pad(s, {tools::DiyPadKind::Action, player, static_cast<std::size_t>(tools::Action::Lightning)}, rt));
        release(); push(player, lt); push(player, rt);
        read_inputs(shared, 0, s, pads, false, false);
        const auto input = shared.screens[player].input();
        CHECK_EQ(input.controls2 & m3::games::kSwordControl, 0);
        CHECK_EQ(input.controls & 0x0b, 0); // Beat, Charge, Jump.
    }
    // Existing overlapping shortcuts must yield to the actual gameplay input, including after reloading old values.
    for (std::size_t player = 0; player < 2; ++player) {
        for (int overlap = 0; overlap < 4; ++overlap) {
            release(); s = tools::Settings{};
            for (auto& keys : s.keys) keys.fill(0);
            for (auto& bindings : s.pad_buttons) bindings.fill(0);
            const int rb = tools::pad_button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
            const auto action = static_cast<std::size_t>(tools::Action::Sword);
            CHECK(tools::assign_diy_pad(s, {tools::DiyPadKind::Action, player, action}, rb));
            if (overlap == 0) s.hotkey_pads[static_cast<std::size_t>(tools::Hotkey::Screenshot)] = rb;
            if (overlap == 1) s.pad_menu_button = rb;
            if (overlap == 2) { s.voice_button = rb; s.voice_pad_player = static_cast<int>(player); }
            if (overlap == 3 && player == 0) s.bot_buttons[0] = rb;
            push(player, rb); read_inputs(shared, 0, s, pads, false, false);
            CHECK_EQ(shared.screens[player].input().controls2 & m3::games::kSwordControl, 0);
            CHECK(!tools::pad_shortcut_available(s, pads, SDL_GetGamepadID(pads[player]), rb));
        }
    }
    // Ordinary direction edits keep the actual original movement path; DIY resolves its new conflict.
    for (std::size_t player = 0; player < 2; ++player) {
        release(); s = tools::Settings{};
        for (auto& keys : s.keys) keys.fill(0);
        for (auto& bindings : s.pad_buttons) bindings.fill(0);
        const auto up=static_cast<std::size_t>(tools::Action::Up),thank=tools::kFirstAppeal;
        const int lx=tools::pad_axis(SDL_GAMEPAD_AXIS_LEFTX,true),ly=tools::pad_axis(SDL_GAMEPAD_AXIS_LEFTY,false);
        s.pad_buttons[player][up]=ly; CHECK(tools::assign_diy_pad(s,{tools::DiyPadKind::Action,player,thank},lx));
        push(player,lx); read_inputs(shared,0,s,pads,false,false); CHECK_EQ(shared.screens[player].input().appeals,1);
        s.pad_buttons[player][up]=0; read_inputs(shared,0,s,pads,false,false);
        CHECK_EQ(shared.screens[player].input().appeals,0); CHECK_EQ(s.pad_buttons[player][thank],lx);
        CHECK_EQ(shared.screens[player].input().controls & 0x40,0); // Actual original right movement still executes.
        s.pad_buttons[player][up]=ly; release(); read_inputs(shared,0,s,pads,false,false);
        push(player,lx); read_inputs(shared,0,s,pads,false,false); CHECK_EQ(shared.screens[player].input().appeals,1);
    }
    // Load actual file text through the production loader before driving actual cabinet inputs.
    const auto load_folder=std::filesystem::temp_directory_path() /
        ("diy126-game-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(load_folder); const auto load_file=load_folder/"settings.ini";
    const int rb=tools::pad_button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    for(std::size_t player=0;player<2;++player)
        for(std::size_t action=static_cast<std::size_t>(tools::Action::Sword);action<tools::kActions;++action)
            for(const bool valid:{false,true}) {
                auto fixture=tools::Settings{};
                for(auto& keys:fixture.keys) keys.fill(0);
                for(auto& bindings:fixture.pad_buttons) bindings.fill(0);
                CHECK(tools::save_settings(load_file,fixture));
                {std::ofstream out(load_file,std::ios::app); out<<"p"<<player+1<<"_pad_"<<tools::kActionKeys[action]<<"="<<(valid?std::to_string(rb):"2junk")<<"\n";}
                s=tools::load_settings(load_file); CHECK_EQ(s.pad_buttons[player][action],valid?rb:0);
                CHECK(tools::save_settings(load_file,s)); s=tools::load_settings(load_file);
                release(); push(player,valid?rb:2); read_inputs(shared,0,s,pads,false,false);
                const auto input=shared.screens[player].input();
                if(action==static_cast<std::size_t>(tools::Action::Sword)) CHECK_EQ((input.controls2&m3::games::kSwordControl)==0,valid);
                else if(action==static_cast<std::size_t>(tools::Action::Lightning)) CHECK_EQ((input.controls&0x0b)==0,valid);
                else CHECK_EQ(input.appeals,valid?(1u<<(action-tools::kFirstAppeal)):0u);
                release(); read_inputs(shared,0,s,pads,false,false);
            }
    std::filesystem::remove_all(load_folder);
    // The real original Menu consumes A/B, while only DIY inputs wait for release.
    for(std::size_t player=0;player<2;++player)
        for(std::size_t action=static_cast<std::size_t>(tools::Action::Sword);action<tools::kActions;++action)
            for(const auto button:{SDL_GAMEPAD_BUTTON_EAST,SDL_GAMEPAD_BUTTON_SOUTH}) {
                release(); s=tools::Settings{}; for(auto& keys:s.keys)keys.fill(0); for(auto& bindings:s.pad_buttons)bindings.fill(0);
                const int code=tools::pad_button(button);CHECK(tools::assign_diy_pad(s,{tools::DiyPadKind::Action,player,action},code));
                SDL_Event old;while(SDL_PollEvent(&old)){} diy_input_events={};diy_input_events.synchronize({pads[0],pads[1]},s,pads[0]);
                event_menu.open({"Pause","",{{"Resume","",{},{},[&]{event_menu.close();}}}});
                const auto route=[&]{SDL_Event e;while(SDL_PollEvent(&e)){
                    diy_input_events.observe(s,pads[0],e,event_menu.is_open(),event_menu.capturing(),event_menu.entering_text(),true);
                    event_menu.handle_event(e);
                }};
                push(player,code);route();CHECK(!event_menu.is_open());read_inputs(shared,0,s,pads,false,false);
                auto active=[&]{const auto in=shared.screens[player].input();
                    if(action==static_cast<std::size_t>(tools::Action::Sword))return (in.controls2&m3::games::kSwordControl)==0;
                    if(action==static_cast<std::size_t>(tools::Action::Lightning))return (in.controls&0x0b)==0;
                    return in.appeals==(1u<<(action-tools::kFirstAppeal));};
                CHECK(!active());CHECK(diy_input_events.pad_allowed(pads[1-player],code));
                release();route();push(player,code);route();read_inputs(shared,0,s,pads,false,false);CHECK(active());
                release();route();
            }
    // D-pad navigation must not survive into a DIY command after keyboard Esc closes the menu.
    for(std::size_t player=0;player<2;++player) for(const auto button:{SDL_GAMEPAD_BUTTON_DPAD_UP,SDL_GAMEPAD_BUTTON_DPAD_DOWN,SDL_GAMEPAD_BUTTON_DPAD_LEFT,SDL_GAMEPAD_BUTTON_DPAD_RIGHT}) {
        release();s=tools::Settings{};for(auto& keys:s.keys)keys.fill(0);for(auto& bindings:s.pad_buttons)bindings.fill(0);
        const auto action=static_cast<std::size_t>(tools::Action::ThankYou);const int code=tools::pad_button(button);CHECK(tools::assign_diy_pad(s,{tools::DiyPadKind::Action,player,action},code));
        SDL_Event e;while(SDL_PollEvent(&e)){}diy_input_events={};diy_input_events.synchronize({pads[0],pads[1]},s,pads[0]);
        event_menu.open({"Pause","",{{"Resume","",{},{},[&]{event_menu.close();}}}});push(player,code);
        while(SDL_PollEvent(&e)){diy_input_events.observe(s,pads[0],e,event_menu.is_open(),false,false,true);event_menu.handle_event(e);}
        e={};e.type=SDL_EVENT_KEY_DOWN;e.key.scancode=SDL_SCANCODE_ESCAPE;diy_input_events.observe(s,pads[0],e,true,false,false,true);CHECK(event_menu.handle_event(e));
        read_inputs(shared,0,s,pads,false,false);CHECK_EQ(shared.screens[player].input().appeals,0);
        release();while(SDL_PollEvent(&e))diy_input_events.observe(s,pads[0],e,false,false,false,true);
        push(player,code);while(SDL_PollEvent(&e))diy_input_events.observe(s,pads[0],e,false,false,false,true);
        read_inputs(shared,0,s,pads,false,false);CHECK_EQ(shared.screens[player].input().appeals,1);
    }
    // Original Jump remains a held input after B exits; no original behavior is intercepted.
    release();s=tools::Settings{};for(auto& keys:s.keys)keys.fill(0);for(auto& bindings:s.pad_buttons)bindings.fill(0);
    s.pad_buttons[0][static_cast<std::size_t>(tools::Action::Jump)]=tools::pad_button(SDL_GAMEPAD_BUTTON_EAST);
    event_menu.open({"Pause","",{{"Resume","",{},{},[&]{event_menu.close();}}}});push(0,tools::pad_button(SDL_GAMEPAD_BUTTON_EAST));
    SDL_Event exit_event;while(SDL_PollEvent(&exit_event)){diy_input_events.observe(s,pads[0],exit_event,event_menu.is_open(),false,false,true);event_menu.handle_event(exit_event);}
    read_inputs(shared,0,s,pads,false,false);CHECK_EQ(shared.screens[0].input().controls&0x08,0);
    event_menu.shutdown();SDL_ReleaseWindowFromGPUDevice(event_gpu,event_window);SDL_DestroyWindow(event_window);SDL_DestroyGPUDevice(event_gpu);
    for (auto* pad : pads) {
        const auto id = SDL_GetGamepadID(pad);
        SDL_CloseGamepad(pad); SDL_DetachVirtualJoystick(id);
    }
    SDL_Quit();
    std::printf("Actual frontend read_inputs and arcade appeal sequences: %d cases\n", cases);
    return test::failures() ? 1 : 0;
}
