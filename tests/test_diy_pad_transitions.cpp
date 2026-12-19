#include "diy_pad_bindings.hpp"
#include "ui/menu.hpp"
#include "test.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
using namespace tools;
namespace fs = std::filesystem;
static Settings empty() { Settings s; for (auto& a : s.pad_buttons) a.fill(0); return s; }
static SDL_Gamepad* attach() {
    SDL_VirtualJoystickDesc d; SDL_INIT_INTERFACE(&d); d.type=SDL_JOYSTICK_TYPE_GAMEPAD;
    d.name="DIY 125 transitions"; d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT; d.naxes=SDL_GAMEPAD_AXIS_COUNT;
    auto* p=SDL_OpenGamepad(SDL_AttachVirtualJoystick(&d)); CHECK(p); return p;
}
static void set(SDL_Gamepad* p,int code,bool down,int magnitude=30000) {
    auto* j=SDL_GetGamepadJoystick(p);
    if(code<kPadAxis) CHECK(SDL_SetJoystickVirtualButton(j,code-1,down));
    else { const int a=(code-kPadAxis)/2; CHECK(SDL_SetJoystickVirtualAxis(j,a,static_cast<Sint16>(down?((code-kPadAxis)%2?magnitude:-magnitude):(a>=SDL_GAMEPAD_AXIS_LEFT_TRIGGER?-32768:0)))); }
    SDL_UpdateJoysticks();
}
static std::string read(const fs::path& p) { std::ifstream f(p); return {std::istreambuf_iterator<char>(f),{}}; }
int main(int argc,char** argv) {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
    if(argc==4 && std::string_view(argv[1])=="--reload") {
        const auto s=load_settings(argv[2]); const bool invalid=std::string_view(argv[3])=="invalid";
        CHECK_EQ(s.bot_buttons[0],0); CHECK_EQ(s.invalid_bot_buttons[0],invalid);
        return test::failures()?1:0;
    }
    if(argc==6 && std::string_view(argv[1])=="--conflict") {
        CHECK(SDL_Init(SDL_INIT_GAMEPAD)); const auto s=load_settings(argv[2]);
        const auto kind=static_cast<DiyPadKind>(std::atoi(argv[3]));
        const auto thank=static_cast<std::size_t>(Action::ThankYou); const DiyPadTarget target{kind,0,kind==DiyPadKind::Action?thank:0u};
        const int code=std::atoi(argv[4]); const bool conflict=std::string_view(argv[5])=="blocked";
        CHECK_EQ(!diy_pad_occupied(s,target,code).empty(),conflict);
        auto* pad=attach(); if(!pad) return 2; set(pad,code,true);
        CHECK_EQ(diy_pad_active(s,target,pad,code),!conflict);
        const auto id=SDL_GetGamepadID(pad); SDL_CloseGamepad(pad); SDL_DetachVirtualJoystick(id); SDL_Quit();
        return test::failures()?1:0;
    }
    CHECK(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMEPAD));
    auto* gpu=SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL|SDL_GPU_SHADERFORMAT_METALLIB,false,nullptr);
    auto* window=SDL_CreateWindow("DIY transition test",800,600,SDL_WINDOW_HIDDEN); CHECK(gpu); CHECK(window);
    if(!gpu||!window) return 2; CHECK(SDL_ClaimWindowForGPUDevice(gpu,window)); ui::Menu menu; CHECK(menu.init(gpu,window));
    auto* p1=attach(); auto* p2=attach(); if(!p1||!p2) return 2;
    std::vector<SDL_Gamepad*> connected{p1,p2}; SDL_Gamepad* selected=p1;
    Settings s=empty(); DiyBotEvents events; int fired=0;
    auto drain=[&] { SDL_Event e; while(SDL_PollEvent(&e)) {
        const auto press=events.observe(s,selected,e);
        if(menu.handle_event(e)) continue;
        dispatch_diy_bot(s,selected,press,!menu.is_open(),[&](std::size_t i){CHECK_EQ(i,0u); ++fired; return true;});
    }};
    auto frame=[&] {events.synchronize(connected,selected); drain();};
    frame(); const int rx=pad_axis(SDL_GAMEPAD_AXIS_RIGHTX,true),rb=pad_button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    const int b=pad_button(SDL_GAMEPAD_BUTTON_EAST); s.bot_buttons[0]=rx;
    // Original menu selects another already connected physical device. Held axes must not become a new press.
    for(int direction=0;direction<2;++direction) {
        auto* next=direction?p1:p2;
        menu.open({"Switch","",{{"Select","",{},{},[&]{selected=next;}}}});
        set(next,rx,true); drain(); const int before=fired;
        SDL_Event enter{}; enter.type=SDL_EVENT_KEY_DOWN; enter.key.scancode=SDL_SCANCODE_RETURN;
        CHECK(menu.handle_event(enter)); CHECK(selected==next);
        SDL_Event esc{}; esc.type=SDL_EVENT_KEY_DOWN; esc.key.scancode=SDL_SCANCODE_ESCAPE;
        CHECK(menu.handle_event(esc)); CHECK(!menu.is_open()); frame();
        set(next,rx,true,31000); drain(); CHECK_EQ(fired,before);
        set(next,rx,false); drain(); set(next,rx,true); set(next,rx,false); drain(); CHECK_EQ(fired,before+1);
        s.bot_buttons[0]=rb; set(next,rb,true); set(next,rb,false); drain(); CHECK_EQ(fired,before+2); s.bot_buttons[0]=rx;
    }
    // Pairing gap and new physical connection: prime held input; first released-and-pressed tap still fires.
    selected=nullptr; frame(); set(p2,rx,true); drain(); selected=p2; frame();
    int before=fired; set(p2,rx,true,31000); drain(); CHECK_EQ(fired,before);
    set(p2,rx,false); drain(); set(p2,rx,true); set(p2,rx,false); drain(); CHECK_EQ(fired,before+1);
    auto* p3=attach(); CHECK(p3); connected.push_back(p3); set(p3,rx,true); selected=p3; frame();
    before=fired; set(p3,rx,true,31000); drain(); CHECK_EQ(fired,before);
    set(p3,rx,false); drain(); s.bot_buttons[0]=b; set(p3,b,true); set(p3,b,false); drain(); CHECK_EQ(fired,before+1);
    selected=p1; connected.pop_back(); const auto id3=SDL_GetGamepadID(p3); SDL_CloseGamepad(p3); CHECK(SDL_DetachVirtualJoystick(id3)); frame();

    const auto folder=fs::temp_directory_path()/("diy125-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(folder); const auto file=folder/"settings.ini";
    auto restart=[&](const char* mode) {
        const std::string exe=fs::absolute(argv[0]).string(),path=file.string();
        const char* args[]{exe.c_str(),"--reload",path.c_str(),mode,nullptr}; auto* child=SDL_CreateProcess(args,true); CHECK(child);
        if(child) {int code=-1; CHECK(SDL_WaitProcess(child,true,&code)); CHECK_EQ(code,0); SDL_DestroyProcess(child);}
    };
    auto restart_conflict=[&](DiyPadKind kind,int code,bool blocked) {
        const std::string exe=fs::absolute(argv[0]).string(),path=file.string(),k=std::to_string(static_cast<int>(kind)),c=std::to_string(code);
        const char* args[]{exe.c_str(),"--conflict",path.c_str(),k.c_str(),c.c_str(),blocked?"blocked":"free",nullptr};
        auto* child=SDL_CreateProcess(args,true); CHECK(child); if(child) {int rc=-1; CHECK(SDL_WaitProcess(child,true,&rc)); CHECK_EQ(rc,0); SDL_DestroyProcess(child);}
    };
    // Strict values including reserved numeric gap, partial parse, overflow, signs and missing text.
    for(const std::string value:{"500","-1","1012","999999999999999999999","2junk","junk","","+2"}) {
        {std::ofstream f(file); f<<"bot_button_0="<<value<<"\n";} const auto raw=read(file);
        auto loaded=load_settings(file); CHECK_EQ(loaded.bot_buttons[0],0); CHECK(loaded.invalid_bot_buttons[0]); CHECK_EQ(read(file),raw);
        restart("invalid"); CHECK_EQ(read(file),raw); CHECK(save_settings(file,loaded)); restart("valid");
        CHECK(!load_settings(file).invalid_bot_buttons[0]);
        clear_diy_bot(loaded,0,false); CHECK(loaded.invalid_bot_buttons[0]);
        CHECK(assign_diy_pad(loaded,{DiyPadKind::Bot,0,0},rb)); CHECK(!loaded.invalid_bot_buttons[0]);
        loaded.invalid_bot_buttons[0]=true; clear_diy_bot(loaded,0,true); CHECK(!loaded.invalid_bot_buttons[0]);
    }
    for(const int code:{0,1,static_cast<int>(SDL_GAMEPAD_BUTTON_COUNT),1000,1011}) {
        {std::ofstream f(file); f<<"bot_button_0="<<code<<"\n";}
        const auto loaded=load_settings(file); CHECK_EQ(loaded.bot_buttons[0],code); CHECK(!loaded.invalid_bot_buttons[0]);
    }
    // Original clear/default operations are not vetoed or rewritten: DIY display and runtime resolve current occupancy.
    const auto up=static_cast<std::size_t>(Action::Up),thank=static_cast<std::size_t>(Action::ThankYou);
    const int lx=pad_axis(SDL_GAMEPAD_AXIS_LEFTX,true),ly=pad_axis(SDL_GAMEPAD_AXIS_LEFTY,false),du=pad_button(SDL_GAMEPAD_BUTTON_DPAD_UP);
    s=empty(); s.pad_buttons[0][up]=ly; CHECK(assign_diy_pad(s,{DiyPadKind::Action,0,thank},lx));
    DiyPadStatusChanges statuses; CHECK(statuses.update(s).empty());
    s.pad_buttons[0][up]=0; // Same assignment as the untouched original normal clear callback.
    const auto notices=statuses.update(s); CHECK_EQ(notices.size(),1u); CHECK(notices[0].find("Movement")!=std::string::npos);
    CHECK_EQ(s.pad_buttons[0][thank],lx); CHECK(!diy_pad_status_suffix(menu,s,{DiyPadKind::Action,0,thank},lx).empty());
    set(p1,lx,true); drain(); CHECK(!diy_pad_active(s,{DiyPadKind::Action,0,thank},p1,lx)); set(p1,lx,false); drain();
    CHECK(statuses.update(s).empty()); s.pad_buttons[0][up]=ly; CHECK(statuses.update(s).empty());
    set(p1,lx,true); drain(); CHECK(diy_pad_active(s,{DiyPadKind::Action,0,thank},p1,lx)); set(p1,lx,false); drain();
    for(const auto kind:{DiyPadKind::Action,DiyPadKind::Voice,DiyPadKind::Bot}) {
        s=empty(); const DiyPadTarget target{kind,0,kind==DiyPadKind::Action?thank:0u}; CHECK(assign_diy_pad(s,target,du));
        statuses={}; CHECK(statuses.update(s).empty());
        if(kind==DiyPadKind::Bot) s.pad_buttons[0]=Settings::defaults().pad_buttons[0]; // Original reset retains Bot bindings.
        else s.pad_buttons[0][up]=du; // Original ordinary direction rebind retains action/voice bindings.
        CHECK_EQ(diy_pad_occupied(s,target,du),"Up"); CHECK_EQ(statuses.update(s).size(),1u);
        CHECK(diy_pad_status_suffix(menu,s,target,du).find("Up")!=std::string::npos);
        CHECK(save_settings(file,s)); const auto loaded=load_settings(file); CHECK_EQ(diy_pad_occupied(loaded,target,du),"Up"); restart_conflict(kind,du,true);
        CHECK_EQ(settings_text(s),settings_text(loaded)); set(p1,du,true); set(p1,du,false); drain(); CHECK(!diy_pad_active(s,target,p1,du));
        before=fired; set(p1,du,true); drain(); CHECK_EQ(fired,before); // Occupied input never defers a command.
        s.pad_buttons[0][up]=0; CHECK(statuses.update(s).empty()); CHECK(diy_pad_status_suffix(menu,s,target,du).empty());
        frame(); CHECK_EQ(fired,before); set(p1,du,false); drain();
        before=fired; set(p1,du,true); drain(); CHECK(diy_pad_active(s,target,p1,du)); if(kind==DiyPadKind::Bot) CHECK_EQ(fired,before+1);
        set(p1,du,false); drain(); CHECK(save_settings(file,s)); CHECK_EQ(settings_text(s),settings_text(load_settings(file))); restart_conflict(kind,du,false);
    }
    s=empty(); s.bot_buttons[0]=du; statuses={}; statuses.update(s); s.pad_buttons[1][up]=du;
    CHECK(statuses.update(s).empty()); CHECK(diy_pad_occupied(s,{DiyPadKind::Bot,0,0},du).empty());
    menu.shutdown(); SDL_ReleaseWindowFromGPUDevice(gpu,window); SDL_DestroyWindow(window); SDL_DestroyGPUDevice(gpu);
    for(auto* p:connected) {const auto id=SDL_GetGamepadID(p); SDL_CloseGamepad(p); CHECK(SDL_DetachVirtualJoystick(id));}
    SDL_Quit(); fs::remove_all(folder);
    std::cout<<"125: physical-device switches, pairing/hotplug baseline, first short taps, strict invalid load/new-process/save, ordinary clear/default conflict display/runtime and P1/P2 independence checked.\n";
    return test::failures()?1:0;
}
