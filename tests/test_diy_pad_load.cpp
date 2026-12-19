#include "diy_pad_bindings.hpp"
#include "test.hpp"
#include <chrono>
#include <iostream>
using namespace tools;
namespace fs = std::filesystem;
static std::string read(const fs::path& file) {
    std::ifstream in(file); return {std::istreambuf_iterator<char>(in), {}};
}
static void verify(const Settings& s, std::size_t player, std::size_t action, int code) {
    CHECK_EQ(s.pad_buttons[player][action], code);
    CHECK_EQ(s.pad_buttons[1-player][action], pad_button(SDL_GAMEPAD_BUTTON_RIGHT_STICK));
    CHECK_EQ(s.pad_buttons[player][static_cast<std::size_t>(Action::Jump)], 2); // Original atoi behavior unchanged.
    CHECK_EQ(s.keys[player][action], 2); // Keyboard fields are outside the DIY pad validation.
}
int main(int argc, char** argv) {
    if (argc == 6 && std::string_view(argv[1]) == "--reload") {
        const auto s=load_settings(argv[2]);
        const auto player=static_cast<std::size_t>(std::atoi(argv[3])), action=static_cast<std::size_t>(std::atoi(argv[4]));
        const int code=std::atoi(argv[5]); verify(s,player,action,code);
        CHECK(SDL_Init(SDL_INIT_GAMEPAD));
        SDL_VirtualJoystickDesc desc; SDL_INIT_INTERFACE(&desc); desc.type=SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.name="Reloaded DIY pad field"; desc.nbuttons=SDL_GAMEPAD_BUTTON_COUNT; desc.naxes=SDL_GAMEPAD_AXIS_COUNT;
        auto* pad=SDL_OpenGamepad(SDL_AttachVirtualJoystick(&desc)); CHECK(pad);
        if(pad) {
            auto* joy=SDL_GetGamepadJoystick(pad); const int input=code?code:2;
            if(input<kPadAxis) CHECK(SDL_SetJoystickVirtualButton(joy,input-1,true));
            else CHECK(SDL_SetJoystickVirtualAxis(joy,(input-kPadAxis)/2,(input-kPadAxis)%2?32767:-32768));
            SDL_UpdateJoysticks(); const DiyPadTarget target{DiyPadKind::Action,player,action};
            CHECK_EQ(diy_pad_active(s,target,pad,code),code!=0&&diy_pad_occupied(s,target,code).empty());
            const auto id=SDL_GetGamepadID(pad); SDL_CloseGamepad(pad); CHECK(SDL_DetachVirtualJoystick(id));
        }
        SDL_Quit(); return test::failures() ? 1 : 0;
    }
    CHECK(SDL_Init(SDL_INIT_GAMEPAD));
    const auto folder = fs::temp_directory_path() / ("diy-pad-load-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(folder); const auto file = folder / "settings.ini";
    const auto restart = [&](std::size_t player, std::size_t action, int code) {
        const std::string exe=fs::absolute(argv[0]).string(), path=file.string(), p=std::to_string(player), a=std::to_string(action), c=std::to_string(code);
        const char* args[]{exe.c_str(), "--reload", path.c_str(), p.c_str(), a.c_str(), c.c_str(), nullptr};
        auto* child=SDL_CreateProcess(args,true); CHECK(child);
        if(child) {int rc=-1; CHECK(SDL_WaitProcess(child,true,&rc)); CHECK_EQ(rc,0); SDL_DestroyProcess(child);}
    };
    int cases=0;
    std::vector<std::pair<std::string,int>> values{{"2junk",0},{"junk",0},{"",0},{"-1",0},{"+2",0},
        {"500",0},{"999",0},{"1012",0},{"999999999999999999999999999999",0},{"2 3",0},{"2.0",0},
        {"2147483648",0},{"-2147483649",0},{"0",0},{"2",2},{"0002",2},{"  2  ",2}};
    for(int code=1;code<=SDL_GAMEPAD_BUTTON_COUNT;++code) values.emplace_back(std::to_string(code),code);
    for(int code=kPadAxis;code<kPadAxis+SDL_GAMEPAD_AXIS_COUNT*2;++code) values.emplace_back(std::to_string(code),valid_diy_pad_input(code)?code:0);
    for(std::size_t player=0;player<2;++player)
        for(std::size_t action=static_cast<std::size_t>(Action::Sword);action<kActions;++action)
            for(const auto& [raw,code]:values) {
                const std::string pre="p"+std::to_string(player+1), other="p"+std::to_string(2-player);
                {std::ofstream out(file); out<<pre<<"_pad_"<<kActionKeys[action]<<"="<<raw<<"\n"
                    <<other<<"_pad_"<<kActionKeys[action]<<"="<<pad_button(SDL_GAMEPAD_BUTTON_RIGHT_STICK)<<"\n"
                    <<pre<<"_pad_jump=2junk\n"<<pre<<"_"<<kActionKeys[action]<<"=2junk\n";}
                const auto before=read(file); const auto s=load_settings(file); verify(s,player,action,code); CHECK_EQ(read(file),before);
                // Every field/value round-trips; representative invalid/valid input also starts a new process before and after save.
                const bool child=raw=="2junk" || raw=="2" || raw=="11" || raw=="1007" || raw=="999999999999999999999999999999";
                if(child) {restart(player,action,code); CHECK_EQ(read(file),before);}
                CHECK(save_settings(file,s)); const auto loaded=load_settings(file); verify(loaded,player,action,code); CHECK_EQ(settings_text(s),settings_text(loaded));
                if(child) restart(player,action,code);
                ++cases;
            }
    CHECK(load_settings(folder/"missing.ini").pad_buttons==Settings::defaults().pad_buttons);
    // Valid-but-occupied values are retained; loading does not invent a remap or clear duplicates.
    {std::ofstream out(file); out<<"p1_pad_thank_you=2\np1_pad_jump=2\np2_pad_thank_you=2\np2_pad_jump=2\n";}
    const auto overlap=load_settings(file);
    for(std::size_t p=0;p<2;++p) {
        const auto a=static_cast<std::size_t>(Action::ThankYou); CHECK_EQ(overlap.pad_buttons[p][a],2);
        CHECK_EQ(diy_pad_occupied(overlap,{DiyPadKind::Action,p,a},2),"Jump");
    }
    SDL_Quit(); fs::remove_all(folder);
    std::cout<<"DIY pad load: "<<cases<<" P1/P2/field/value cases, untouched original/keyboard parser, no load writes, save/reload and new-process checks passed.\n";
    return test::failures()?1:0;
}
