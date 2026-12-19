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
 const auto folder=fs::temp_directory_path()/("diy127-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));fs::create_directories(folder);const auto file=folder/"settings.ini";
 {std::ofstream f(file);f<<"p1_pad_sword=1008\np2_pad_thank_you=1010\nvoice_button=1008\n";for(int i=0;i<9;++i)f<<"bot_button_"<<i<<"="<<(i%2?1008:1010)<<"\n";}
 auto loaded=load_settings(file);CHECK_EQ(loaded.voice_button,0);for(int code:loaded.bot_buttons)CHECK_EQ(code,0);CHECK_EQ(loaded.pad_buttons[0][static_cast<std::size_t>(Action::Sword)],0);CHECK_EQ(loaded.pad_buttons[1][static_cast<std::size_t>(Action::ThankYou)],0);
 for(const int code:{1008,1010}){CHECK(valid_pad_input(code));CHECK(!valid_diy_pad_input(code));CHECK(!assign_diy_pad(loaded,{DiyPadKind::Voice,0},code));CHECK(!assign_diy_pad(loaded,{DiyPadKind::Bot,0,0},code));}
 loaded.voice_pad_player=1;loaded.voice_button=rb;CHECK(save_settings(file,loaded));
 const std::string exe=fs::absolute(argv[0]).string(),path=file.string();const char* args[]{exe.c_str(),"--reload",path.c_str(),nullptr};auto* child=SDL_CreateProcess(args,true);CHECK(child);if(child){int rc=-1;CHECK(SDL_WaitProcess(child,true,&rc));CHECK_EQ(rc,0);SDL_DestroyProcess(child);}
 menu.shutdown();SDL_ReleaseWindowFromGPUDevice(gpu,w);SDL_DestroyWindow(w);SDL_DestroyGPUDevice(gpu);for(auto*p:pads){auto id=SDL_GetGamepadID(p);SDL_CloseGamepad(p);SDL_DetachVirtualJoystick(id);}SDL_Quit();fs::remove_all(folder);
 std::cout<<"127: "<<pulses<<" P1/P2 voice pulse families; menu consumption, free RB, Hold/Toggle, OR, physical switch, capture/context, invalid trigger load/save/new-process checked.\n";
 return test::failures()?1:0;
}
