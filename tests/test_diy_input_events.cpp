#include "diy_input_events.hpp"
#include "voice_transmit.hpp"
#include "ui/menu.hpp"
#include "test.hpp"
#include <chrono>
#include <iostream>
using namespace tools;
namespace fs=std::filesystem;
static Settings empty(){Settings s;for(auto& a:s.pad_buttons)a.fill(0);return s;}
int main(int argc,char** argv){
 if(argc==3 && std::string_view(argv[1])=="--reload") {
  const auto s=load_settings(argv[2]);CHECK_EQ(s.voice_pad_player,1);CHECK_EQ(s.voice_button,pad_button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER));
  for(auto v:s.bot_buttons)CHECK_EQ(v,0);
  CHECK_EQ(s.pad_buttons[0][static_cast<std::size_t>(Action::Sword)],0);
  CHECK_EQ(s.pad_buttons[1][static_cast<std::size_t>(Action::ThankYou)],0);
  CHECK(SDL_Init(SDL_INIT_GAMEPAD));SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.name="Reloaded 127 voice";d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;d.naxes=SDL_GAMEPAD_AXIS_COUNT;
  auto* p=SDL_OpenGamepad(SDL_AttachVirtualJoystick(&d));CHECK(p);if(p){SDL_Event e;while(SDL_PollEvent(&e)){} DiyInputEvents inputs;VoiceShortcut v;inputs.synchronize({p},s,p);CHECK(!inputs.voice_update(v,s,p,true,true,true,1));
   for(bool pressed:{true,false}){CHECK(SDL_SetJoystickVirtualButton(SDL_GetGamepadJoystick(p),SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,pressed));SDL_UpdateJoysticks();}
   while(SDL_PollEvent(&e))inputs.observe(s,p,e,false,false,false,true);
   CHECK(inputs.voice_update(v,s,p,true,true,true,1));auto id=SDL_GetGamepadID(p);SDL_CloseGamepad(p);SDL_DetachVirtualJoystick(id);}
  SDL_Quit();return test::failures()?1:0;
 }
 SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");CHECK(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMEPAD));
 std::array<SDL_Gamepad*,2> pads{};for(auto& p:pads){SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.name="DIY event routing test";d.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;d.naxes=SDL_GAMEPAD_AXIS_COUNT;p=SDL_OpenGamepad(SDL_AttachVirtualJoystick(&d));CHECK(p);if(!p)return 2;}
 auto* gpu=SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL|SDL_GPU_SHADERFORMAT_METALLIB,false,nullptr);auto* w=SDL_CreateWindow("DIY event test",800,600,SDL_WINDOW_HIDDEN);CHECK(gpu&&w);if(!gpu||!w)return 2;
 CHECK(SDL_ClaimWindowForGPUDevice(gpu,w));ui::Menu menu;CHECK(menu.init(gpu,w));
 Settings s=empty();DiyInputEvents inputs;VoiceShortcut voice;bool toggle=true,allowed=true;std::size_t selected=0;
 const auto vp=[&]{return pads[selected];};
 const auto tick=[&]{return inputs.voice_update(voice,s,vp(),true,allowed,toggle,1);};
 const auto drain=[&]{SDL_Event e;while(SDL_PollEvent(&e)){
  const bool edit=menu.capturing()||(menu.is_open()&&menu.top_name()=="Controls")||menu.entering_text();
  inputs.observe(s,vp(),e,menu.is_open(),menu.capturing(),menu.entering_text(),!edit);menu.handle_event(e);
 }};
 const auto set=[&](std::size_t p,int code,bool down){auto* j=SDL_GetGamepadJoystick(pads[p]);if(code<kPadAxis)CHECK(SDL_SetJoystickVirtualButton(j,code-1,down));else{int a=(code-kPadAxis)/2;CHECK(SDL_SetJoystickVirtualAxis(j,a,static_cast<Sint16>(down?((code-kPadAxis)%2?30000:-30000):(a>=SDL_GAMEPAD_AXIS_LEFT_TRIGGER?-32768:0))));}SDL_UpdateJoysticks();};
 const auto reset=[&]{menu.close();s=empty();allowed=false;for(auto* p:pads){auto*j=SDL_GetGamepadJoystick(p);for(int b=0;b<SDL_GAMEPAD_BUTTON_COUNT;++b)SDL_SetJoystickVirtualButton(j,b,false);for(int a=0;a<SDL_GAMEPAD_AXIS_COUNT;++a)SDL_SetJoystickVirtualAxis(j,a,a>=SDL_GAMEPAD_AXIS_LEFT_TRIGGER?-32768:0);}SDL_UpdateJoysticks();drain();inputs={};voice={};selected=0;toggle=true;allowed=true;};
 const int b=pad_button(SDL_GAMEPAD_BUTTON_EAST),a=pad_button(SDL_GAMEPAD_BUTTON_SOUTH),rb=pad_button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER),du=pad_button(SDL_GAMEPAD_BUTTON_DPAD_UP);
 const auto prime=[&]{inputs.synchronize({pads[0],pads[1]},s,vp());CHECK(!tick());};
 // P1/P2, every actual button and relevant axes: complete down/up in one event batch toggles once.
 int pulses=0;
 std::vector<int> codes;for(int c=1;c<=SDL_GAMEPAD_BUTTON_COUNT;++c)if(c!=pad_button(SDL_GAMEPAD_BUTTON_GUIDE)&&c!=pad_button(SDL_GAMEPAD_BUTTON_TOUCHPAD))codes.push_back(c);
 for(int c=kPadAxis;c<kPadAxis+SDL_GAMEPAD_AXIS_COUNT*2;++c)if(valid_diy_pad_input(c)&&(c-kPadAxis)/2>=SDL_GAMEPAD_AXIS_RIGHTX)codes.push_back(c);
 for(std::size_t p=0;p<2;++p)for(int code:codes){reset();selected=p;s.voice_pad_player=static_cast<int>(p);s.voice_button=code;prime();
  set(p,code,true);set(p,code,false);drain();CHECK(tick());CHECK(tick());
  set(p,code,true);drain();CHECK(tick());CHECK(tick());set(p,code,false);drain();CHECK(!tick());
  set(1-p,code,true);set(1-p,code,false);drain();CHECK(!tick());++pulses;
 }
 // Menu B back / A Resume: no voice toggle or DIY held action until a fresh release/press.
 for(auto code:{a,b})for(std::size_t p=0;p<2;++p){reset();selected=p;s.voice_pad_player=static_cast<int>(p);s.voice_button=code;prime();
  menu.open({"Pause","",{{"Resume","",{},{},[&]{menu.close();}}}});set(p,code,true);drain();CHECK(!menu.is_open());CHECK(!tick());CHECK(!inputs.pad_allowed(pads[p],code));
  CHECK(inputs.pad_allowed(pads[1-p],code));set(p,code,false);drain();CHECK(!tick());CHECK(inputs.pad_allowed(pads[p],code));set(p,code,true);set(p,code,false);drain();CHECK(tick());
 }
 // D-pad navigation/clear never becomes a queued voice click, while an unrelated RB remains usable in-menu.
 for(auto code:{du,pad_button(SDL_GAMEPAD_BUTTON_NORTH)}){reset();s.voice_button=code;prime();menu.open({"Pause","",{{"Item","",{},{},[]{},false,[]{}}}});set(0,code,true);set(0,code,false);drain();CHECK(menu.is_open());CHECK(!tick());}
 reset();s.voice_button=rb;prime();menu.open({"Pause","",{{"Resume","",{},{},[&]{menu.close();}}}});set(0,rb,true);set(0,rb,false);drain();CHECK(menu.is_open());CHECK(tick());
 // Hold stops at release, including a complete short pulse; it never extends microphone-on time.
 reset();s.voice_button=rb;toggle=false;prime();set(0,rb,true);drain();CHECK(tick());set(0,rb,false);drain();CHECK(!tick());set(0,rb,true);set(0,rb,false);drain();CHECK(!tick());
 // Keyboard+pad OR state: releasing one while the other remains held cannot finish a second click.
 reset();s.voice_key=SDL_SCANCODE_Q;s.voice_button=rb;prime();
 SDL_Event k{};k.type=SDL_EVENT_KEY_DOWN;k.key.scancode=SDL_SCANCODE_Q;inputs.observe(s,vp(),k,false,false,false,true);CHECK(!tick());
 set(0,rb,true);drain();CHECK(!tick());k.type=SDL_EVENT_KEY_UP;inputs.observe(s,vp(),k,false,false,false,true);CHECK(!tick());set(0,rb,false);drain();CHECK(tick());
 // Multiple complete clicks and keyboard repeats retain their event order.
 reset();s.voice_key=SDL_SCANCODE_Q;prime();
 for(int n=0;n<3;++n){k.type=SDL_EVENT_KEY_DOWN;k.key.repeat=false;inputs.observe(s,vp(),k,false,false,false,true);k.key.repeat=true;inputs.observe(s,vp(),k,false,false,false,true);k.type=SDL_EVENT_KEY_UP;inputs.observe(s,vp(),k,false,false,false,true);}CHECK(tick());
 // Switching physical controllers while the new one is held cannot synthesize a click.
 reset();s.voice_button=rb;prime();set(1,rb,true);drain();selected=1;inputs.synchronize({pads[0],pads[1]},s,vp());CHECK(!tick());set(1,rb,false);drain();CHECK(!tick());set(1,rb,true);set(1,rb,false);drain();CHECK(tick());
 // Pairing activation after the original filter skipped pending-device events must prime held state.
 reset();s.voice_button=rb;prime();inputs.synchronize({pads[0],pads[1]},s,nullptr);CHECK(!inputs.voice_update(voice,s,nullptr,true,true,true,1));
 set(1,rb,true);{SDL_Event skipped;while(SDL_PollEvent(&skipped)){}}selected=1;inputs.synchronize({pads[0],pads[1]},s,vp());CHECK(!tick());
 set(1,rb,false);drain();CHECK(!tick());set(1,rb,true);set(1,rb,false);drain();CHECK(tick());
 // A switch and its first fresh press in the SAME event batch must not be swallowed by re-sampling.
 reset();s.voice_button=rb;prime();selected=1;
 set(1,rb,true);set(1,rb,false);drain();CHECK(tick());
 // Settings change while held / capture / disabled context cannot defer their press into a later context.
 reset();s.voice_button=rb;prime();allowed=false;set(0,rb,true);set(0,rb,false);drain();CHECK(!tick());allowed=true;CHECK(!tick());set(0,rb,true);set(0,rb,false);drain();CHECK(tick());
 reset();s.voice_button=rb;prime();menu.open({"Controls","",{}});menu.capture("Binding",[&](const SDL_Event&e){return e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN;});set(0,rb,true);drain();menu.close();CHECK(!tick());set(0,rb,false);drain();CHECK(!tick());set(0,rb,true);set(0,rb,false);drain();CHECK(tick());
 // First real tap after a disabled context is accepted even before the first new frame update.
 reset();s.voice_button=rb;prime();allowed=false;CHECK(!tick());allowed=true;set(0,rb,true);set(0,rb,false);drain();CHECK(tick());
 // A microphone-test update uses allowed=false and drains its edges before returning to room voice.
 reset();s.voice_button=rb;prime();allowed=false;set(0,rb,true);set(0,rb,false);drain();CHECK(!tick());allowed=true;CHECK(!tick());
 // Replay the four 0.2.127 counterexamples through genuine Menu and SDL events.
 DiyMenuOperations operations;
 int chord_opens=0;
 const auto route = [&](const SDL_Event& event) {
    const bool open = menu.is_open(), capture = menu.capturing(), text = menu.entering_text();
    const bool typing_code = open && !text && SDL_TextInputActive(w);
    if (typing_code) inputs.enter_code_input(s,vp(),true);
    const auto observe = [&](std::optional<bool> operation) {
        inputs.observe(s, vp(), event, open, capture, text, !text && !capture, true, typing_code, operation);
    };
    if (open && !capture && menu.top_name()=="Bot settings" && operations.needs_result(event))
        operations.handle(menu, event, observe);
    else {
        observe(std::nullopt);
        const bool handled = menu.handle_event(event);
        if (!handled && !open && event.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
            if (auto* source=SDL_GetGamepadFromID(event.gbutton.which)) {
                const bool both=SDL_GetGamepadButton(source,SDL_GAMEPAD_BUTTON_BACK) &&
                    SDL_GetGamepadButton(source,SDL_GAMEPAD_BUTTON_START);
                if (both) {
                    ++chord_opens;
                    menu.open({"Pause","",{{"Resume","",{},{},[&]{menu.close();}}}});
                    inputs.opened_by_pad_chord(s,vp(),true,event.gbutton);
                }
            }
        }
    }
 };
 const auto route_pending = [&] {
    SDL_Event event;
    while (SDL_PollEvent(&event)) route(event);
 };
 const auto send_key = [&](SDL_Scancode key, bool pressed, bool repeat=false) {
    SDL_Event event{};
    event.type = pressed ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.scancode = key;
    event.key.repeat = repeat;
    route(event);
 };
 reset(); s.voice_key=SDL_SCANCODE_Q; prime();
 auto name=std::make_shared<ui::CodeInput>();
 name->alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZ";
 name->length=10;
 ui::MenuPage code_page{"Player name","",{}};
 code_page.code=name;
 menu.open(std::move(code_page));
 CHECK(!menu.entering_text() && SDL_TextInputActive(w));
 send_key(SDL_SCANCODE_Q,true);
 SDL_Event typed{};
 typed.type=SDL_EVENT_TEXT_INPUT;
 typed.text.text="Q";
 route(typed);
 send_key(SDL_SCANCODE_Q,false);
 CHECK_EQ(name->text,"Q"); CHECK(!tick());
 menu.close();
 send_key(SDL_SCANCODE_Q,true); send_key(SDL_SCANCODE_Q,false); CHECK(tick());

 // A press started before the text page must not complete inside it or after exiting.
 for (bool separate_frames : {false,true}) {
    for (bool release_inside : {false,true}) {
        reset(); s.voice_key=SDL_SCANCODE_Q; prime();
        send_key(SDL_SCANCODE_Q,true);
        if (separate_frames) CHECK(!tick());
        ui::MenuPage page{"Player name","",{}};
        page.code=std::make_shared<ui::CodeInput>();
        page.code->alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZ";
        menu.open(std::move(page));
        CHECK(SDL_TextInputActive(w));
        if (!release_inside) send_key(SDL_SCANCODE_ESCAPE,true);
        send_key(SDL_SCANCODE_Q,false);
        CHECK(!tick());
        menu.close();
        send_key(SDL_SCANCODE_Q,true); send_key(SDL_SCANCODE_Q,false); CHECK(tick());
    }
 }

 // Real Menu plus the original fixed-shortcut predicate, with both press orders and both PTT modes.
 for (std::size_t player=0;player<2;++player) {
    const int back=pad_button(SDL_GAMEPAD_BUTTON_BACK), start=pad_button(SDL_GAMEPAD_BUTTON_START);
    for (int first : {back,start}) for (int binding : {back,start}) {
        for (bool split : {false,true}) for (bool mode : {false,true}) {
            reset(); selected=player; s.voice_pad_player=static_cast<int>(player);
            s.voice_button=binding; toggle=mode; prime();
            const int second=first==back?start:back;
            set(player,first,true);
            if (split) {route_pending(); CHECK_EQ(tick(),!mode && first==binding);}
            const int opens_before=chord_opens;
            set(player,second,true); route_pending();
            CHECK_EQ(chord_opens,opens_before+1); CHECK_EQ(menu.is_open(),split); CHECK(!tick());
            set(player,first,false); set(player,second,false); route_pending(); CHECK(!tick());
            menu.close();
            set(player,binding,true); route_pending(); CHECK_EQ(tick(),!mode);
            set(player,binding,false); route_pending(); CHECK_EQ(tick(),mode);
        }
    }
 }
 // A completed Toggle and an independent keyboard Hold are not cancelled by the chord.
 for (bool mode : {false,true}) {
    reset(); s.voice_key=SDL_SCANCODE_Q;
    const int back=pad_button(SDL_GAMEPAD_BUTTON_BACK), start=pad_button(SDL_GAMEPAD_BUTTON_START);
    s.voice_button=start; toggle=mode; prime();
    send_key(SDL_SCANCODE_Q,true);
    if (mode) send_key(SDL_SCANCODE_Q,false);
    CHECK(tick());
    const int opens_before=chord_opens;
    set(0,back,true); set(0,start,true); route_pending(); CHECK_EQ(chord_opens,opens_before+1); CHECK(tick());
    set(0,start,false); set(0,back,false); route_pending(); CHECK(tick());
    if (!mode) {send_key(SDL_SCANCODE_Q,false); CHECK(!tick());}
 }
 for (const auto button : {SDL_GAMEPAD_BUTTON_NORTH,SDL_GAMEPAD_BUTTON_DPAD_LEFT,SDL_GAMEPAD_BUTTON_DPAD_RIGHT}) {
    for (const bool has_operation : {false,true}) {
        reset(); s.voice_button=pad_button(button); prime();
        int calls=0;
        ui::MenuPage page{"Bot settings","",{{"Resume","",{},{},[]{}}}};
        if (has_operation && button==SDL_GAMEPAD_BUTTON_NORTH) page.items.front().clear=[&]{++calls;};
        else if (has_operation) page.items.front().change=[&](int){++calls;};
        operations.track(page);
        menu.open(std::move(page));
        set(0,s.voice_button,true); set(0,s.voice_button,false); route_pending();
        CHECK_EQ(calls,has_operation?1:0); CHECK_EQ(tick(),!has_operation);
    }
 }

 reset(); s.voice_key=SDL_SCANCODE_UP; prime();
 send_key(SDL_SCANCODE_UP,true); send_key(SDL_SCANCODE_UP,false); CHECK(tick());
 send_key(SDL_SCANCODE_UP,true); CHECK(tick());
 menu.open({"Pause","",{{"Resume","",{},{},[]{}}}});
 send_key(SDL_SCANCODE_UP,true,true); CHECK(tick());
 send_key(SDL_SCANCODE_UP,false); CHECK(tick());
 menu.close();
 send_key(SDL_SCANCODE_UP,true); send_key(SDL_SCANCODE_UP,false); CHECK(!tick());

 // A real remap can omit the old logical button-up. Hold must still stop.
 reset(); s.voice_key=SDL_SCANCODE_Q; s.voice_button=rb; toggle=false; prime();
 set(0,rb,true); route_pending(); CHECK(tick());
 char* raw_mapping=SDL_GetGamepadMapping(pads[0]); CHECK(raw_mapping);
 if (raw_mapping) {
    const std::string original=raw_mapping;
    SDL_free(raw_mapping);
    auto remapped=original;
    const auto at=remapped.find(",rightshoulder:");
    CHECK(at!=std::string::npos);
    if (at!=std::string::npos) {
        const auto value=at+std::string_view(",rightshoulder:").size();
        remapped.replace(value,remapped.find(',',value)-value,"b0");
        const auto id=SDL_GetGamepadID(pads[0]);
        CHECK(SDL_SetGamepadMapping(id,remapped.c_str()));
        SDL_UpdateJoysticks();
        bool saw_remap=false;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            saw_remap |= event.type==SDL_EVENT_GAMEPAD_REMAPPED && event.gdevice.which==id;
            route(event);
        }
        CHECK(saw_remap);
        CHECK(!SDL_GetGamepadButton(pads[0],SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)); CHECK(!tick());
        set(0,rb,false); route_pending(); CHECK(!tick());
        send_key(SDL_SCANCODE_Q,true); CHECK(tick());
        CHECK(SDL_SetGamepadMapping(id,original.c_str())); SDL_UpdateJoysticks(); route_pending();
        CHECK(tick()); // A remap must not interrupt the independently held keyboard source.
        send_key(SDL_SCANCODE_Q,false); CHECK(!tick());
        set(0,rb,true); route_pending(); CHECK(tick());
        set(0,rb,false); route_pending(); CHECK(!tick());
    }
 }

 reset(); selected=1; s.voice_pad_player=1; s.voice_button=rb; toggle=false; prime();
 set(1,rb,true); route_pending(); CHECK(tick());
 const auto removed=SDL_GetGamepadID(pads[1]);
 SDL_CloseGamepad(pads[1]); CHECK(SDL_DetachVirtualJoystick(removed)); pads[1]=nullptr;
 inputs.synchronize({pads[0]},s,nullptr); route_pending(); CHECK(!tick());
 SDL_VirtualJoystickDesc replacement; SDL_INIT_INTERFACE(&replacement);
 replacement.type=SDL_JOYSTICK_TYPE_GAMEPAD; replacement.name="Replacement DIY test pad";
 replacement.nbuttons=SDL_GAMEPAD_BUTTON_COUNT; replacement.naxes=SDL_GAMEPAD_AXIS_COUNT;
 pads[1]=SDL_OpenGamepad(SDL_AttachVirtualJoystick(&replacement));
 CHECK(pads[1]); if (!pads[1]) return 2;
 CHECK(SDL_GetGamepadID(pads[1])!=removed);
 set(1,rb,true); inputs.synchronize({pads[0],pads[1]},s,vp()); route_pending(); CHECK(!tick());
 set(1,rb,false); route_pending(); CHECK(!tick());
 set(1,rb,true); route_pending(); CHECK(tick());
 set(1,rb,false); route_pending(); CHECK(!tick());
 std::cout<<"Remap, code entry, DIY menu callbacks, repeat cancellation and SDL hotplug regressions passed.\n";
 const auto folder=fs::temp_directory_path()/("diy127-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(folder);const auto file=folder/"settings.ini";
 {std::ofstream f(file);f<<"p1_pad_sword=1008\np2_pad_thank_you=1010\nvoice_button=1008\n";for(int i=0;i<9;++i)f<<"bot_button_"<<i<<"="<<(i%2?1008:1010)<<"\n";}
 auto loaded=load_settings(file);CHECK_EQ(loaded.voice_button,0);for(int code:loaded.bot_buttons)CHECK_EQ(code,0);CHECK_EQ(loaded.pad_buttons[0][static_cast<std::size_t>(Action::Sword)],0);CHECK_EQ(loaded.pad_buttons[1][static_cast<std::size_t>(Action::ThankYou)],0);
 for(const int code:{1008,1010}){CHECK(valid_pad_input(code));CHECK(!valid_diy_pad_input(code));CHECK(!assign_diy_pad(loaded,{DiyPadKind::Voice,0},code));CHECK(!assign_diy_pad(loaded,{DiyPadKind::Bot,0,0},code));}
 loaded.voice_pad_player=1;loaded.voice_button=rb;CHECK(save_settings(file,loaded));
 const std::string exe=fs::absolute(argv[0]).string(),path=file.string();const char* args[]{exe.c_str(),"--reload",path.c_str(),nullptr};auto* child=SDL_CreateProcess(args,true);CHECK(child);if(child){int rc=-1;CHECK(SDL_WaitProcess(child,true,&rc));CHECK_EQ(rc,0);SDL_DestroyProcess(child);}
 menu.shutdown();SDL_ReleaseWindowFromGPUDevice(gpu,w);SDL_DestroyWindow(w);SDL_DestroyGPUDevice(gpu);for(auto*p:pads){auto id=SDL_GetGamepadID(p);SDL_CloseGamepad(p);SDL_DetachVirtualJoystick(id);}SDL_Quit();fs::remove_all(folder);
 std::cout<<"128: "<<pulses<<" P1/P2 voice pulse families; menu consumption, free RB, Hold/Toggle, OR, physical switch, capture/context, invalid trigger load/save/new-process checked.\n";
 return test::failures()?1:0;
}
