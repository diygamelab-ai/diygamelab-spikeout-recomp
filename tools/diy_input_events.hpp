#pragma once
#include "diy_pad_bindings.hpp"
#include <optional>

namespace tools {
// Only attach to DIY-owned pages. The original Menu still invokes the callbacks.
class DiyMenuOperations {
    bool performed_ = false;
public:
    template<class Page>
    void track(Page& page) {
        for (auto& item : page.items) {
            if (item.change) item.change = [this, change=std::move(item.change)](int direction) {
                performed_ = true;
                change(direction);
            };
            if (item.clear) item.clear = [this, clear=std::move(item.clear)] {
                performed_ = true;
                clear();
            };
        }
    }

    static bool needs_result(const SDL_Event& event) {
        if (event.type==SDL_EVENT_KEY_DOWN) {
            const auto key=event.key.scancode;
            return key==SDL_SCANCODE_LEFT || key==SDL_SCANCODE_RIGHT || key==SDL_SCANCODE_DELETE;
        }
        if (event.type==SDL_EVENT_GAMEPAD_AXIS_MOTION) return event.gaxis.axis==SDL_GAMEPAD_AXIS_LEFTX;
        if (event.type!=SDL_EVENT_GAMEPAD_BUTTON_DOWN) return false;
        const auto button=event.gbutton.button;
        return button==SDL_GAMEPAD_BUTTON_NORTH || button==SDL_GAMEPAD_BUTTON_DPAD_LEFT ||
            button==SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
    }

    template<class Menu, class Observe>
    bool handle(Menu& menu, const SDL_Event& event, Observe observe) {
        performed_ = false;
        const bool handled = menu.handle_event(event);
        observe(performed_);
        return handled;
    }
};

// DIY input bookkeeping only. Never consumes or rewrites an original SDL/menu event.
class DiyInputEvents {
    using PadState = std::array<bool, kPadAxis + SDL_GAMEPAD_AXIS_COUNT * 2>;
    struct Pad { PadState held{}, blocked{}; };
    struct Levels {
        bool key = false, pad = false;
        bool down() const { return key || pad; }
    };
    struct Edge { bool controller, down, safe, cancelled; };
    std::map<SDL_JoystickID, Pad> pads_;
    std::array<bool, SDL_SCANCODE_COUNT> keys_{}, blocked_keys_{};
    std::vector<Edge> voice_edges_;
    std::array<int64_t, 6> binding_{};
    bool configured_ = false, reset_voice_ = true;
    bool last_toggle_ = false;
    Levels reset_levels_, last_levels_;
    uint64_t last_room_ = 0;
    static PadState snapshot(SDL_Gamepad* pad) {
        PadState state{};
        for (int b=0; b<SDL_GAMEPAD_BUTTON_COUNT; ++b)
            state[static_cast<std::size_t>(b+1)] = SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(b));
        for (int a=0; a<SDL_GAMEPAD_AXIS_COUNT; ++a) {
            const int v=SDL_GetGamepadAxis(pad,static_cast<SDL_GamepadAxis>(a));
            state[static_cast<std::size_t>(kPadAxis+a*2)] = v < -16000;
            state[static_cast<std::size_t>(kPadAxis+a*2+1)] = v > 16000;
        }
        return state;
    }
    Levels levels(const Settings& s, SDL_Gamepad* voice_pad, bool key_available) const {
        const int key=s.voice_key;
        const bool keyboard=key_available && key>0 && key<SDL_SCANCODE_COUNT && keys_[static_cast<std::size_t>(key)] && key_allowed(key);
        const int code=s.voice_button; const auto id=voice_pad?SDL_GetGamepadID(voice_pad):0;
        const auto it=pads_.find(id);
        const bool controller=it!=pads_.end() && code && valid_diy_pad_input(code) &&
            diy_pad_occupied(s,{DiyPadKind::Voice,static_cast<std::size_t>(s.voice_pad_player)},code).empty() &&
            it->second.held[static_cast<std::size_t>(code)] && pad_allowed(voice_pad,code);
        return {keyboard, controller};
    }
    void configure(const Settings& s, SDL_Gamepad* voice_pad, bool key_available) {
        const auto id=voice_pad?SDL_GetGamepadID(voice_pad):0;
        const bool pad_available=s.voice_button && diy_pad_occupied(s,{DiyPadKind::Voice,static_cast<std::size_t>(s.voice_pad_player)},s.voice_button).empty();
        const std::array<int64_t,6> current{s.voice_key,s.voice_button,s.voice_pad_player,id,key_available,pad_available};
        if (!configured_ || current!=binding_) {
            if (!configured_) {
                const auto* state=SDL_GetKeyboardState(nullptr);
                std::copy_n(state,keys_.size(),keys_.begin());
            }
            // Pairing filters pending-device events before DIY sees them. Re-prime on activation;
            // ordinary live-device switches retain their already observed event order.
            if (id && (!pads_.contains(id) || (configured_ && binding_[3]==0))) pads_[id].held=snapshot(voice_pad);
            binding_=current; configured_=true; reset_voice_=true; voice_edges_.clear();
            reset_levels_=levels(s,voice_pad,key_available);
        }
    }
    void cancel_voice_press(bool controller) {
        // Drop only the pending press. Earlier complete clicks and the other source keep their order.
        const auto edge = std::find_if(voice_edges_.rbegin(), voice_edges_.rend(),
            [controller](const Edge& event) { return event.controller == controller; });
        if (edge != voice_edges_.rend() && edge->down)
            voice_edges_.erase(std::next(edge).base());
        voice_edges_.push_back({controller, false, true, true});
    }

    static bool menu_key(int k) {
        return k==SDL_SCANCODE_UP || k==SDL_SCANCODE_DOWN || k==SDL_SCANCODE_LEFT || k==SDL_SCANCODE_RIGHT ||
            k==SDL_SCANCODE_RETURN || k==SDL_SCANCODE_KP_ENTER || k==SDL_SCANCODE_SPACE || k==SDL_SCANCODE_ESCAPE ||
            k==SDL_SCANCODE_BACKSPACE || k==SDL_SCANCODE_DELETE;
    }
public:
    void synchronize(const std::vector<SDL_Gamepad*>& connected, const Settings& s, SDL_Gamepad* voice_pad, bool key_available=true) {
        for (auto* pad:connected) if (pad && !pads_.contains(SDL_GetGamepadID(pad))) pads_[SDL_GetGamepadID(pad)].held=snapshot(pad);
        for (auto it=pads_.begin(); it!=pads_.end();) {
            if (std::none_of(connected.begin(),connected.end(),[&](auto* p){return p && SDL_GetGamepadID(p)==it->first;})) it=pads_.erase(it);
            else ++it;
        }
        configure(s,voice_pad,key_available);
    }
    bool key_allowed(int key) const {
        return key>0 && key<SDL_SCANCODE_COUNT && !blocked_keys_[static_cast<std::size_t>(key)];
    }
    bool pad_allowed(SDL_Gamepad* pad,int code) const {
        if (!pad || !code || !valid_diy_pad_input(code)) return false;
        const auto it=pads_.find(SDL_GetGamepadID(pad));
        return it==pads_.end() || !it->second.blocked[static_cast<std::size_t>(code)];
    }
    // Capture/text entry consumes bindings. Normal menus only use their navigation inputs;
    // unrelated inputs such as RB remain usable for push-to-talk in those menus.
    void observe(const Settings& s, SDL_Gamepad* voice_pad, const SDL_Event& e,
                 bool menu_open, bool capture, bool text, bool safe, bool key_available=true,
                 bool typing_code=false, std::optional<bool> used_by_menu={}) {
        configure(s,voice_pad,key_available);
        const auto before=levels(s,voice_pad,key_available);
        if (e.type==SDL_EVENT_GAMEPAD_REMAPPED) {
            if (auto* device=SDL_GetGamepadFromID(e.gdevice.which)) {
                auto& state=pads_[e.gdevice.which];
                state.held=snapshot(device);
                state.blocked=state.held;
                if (voice_pad && SDL_GetGamepadID(voice_pad)==e.gdevice.which) {
                    std::erase_if(voice_edges_, [](const Edge& edge) { return edge.controller; });
                    voice_edges_.insert(voice_edges_.begin(), Edge{true,false,true,true});
                }
            }
            return;
        }
        bool cancelled=false;
        if (e.type==SDL_EVENT_KEY_DOWN || e.type==SDL_EVENT_KEY_UP) {
            const auto k=static_cast<std::size_t>(e.key.scancode);
            if (k<keys_.size()) {
                const bool held=e.type==SDL_EVENT_KEY_DOWN;
                const bool used=held && menu_open && (capture || text || typing_code || used_by_menu.value_or(menu_key(static_cast<int>(k))));
                keys_[k]=held;
                if (!held) blocked_keys_[k]=false;
                else if (used) { blocked_keys_[k]=true; cancelled=true; }
            }
        } else if (e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type==SDL_EVENT_GAMEPAD_BUTTON_UP || e.type==SDL_EVENT_GAMEPAD_AXIS_MOTION) {
            const bool axis=e.type==SDL_EVENT_GAMEPAD_AXIS_MOTION;
            const auto id=axis?e.gaxis.which:e.gbutton.which;
            auto* pad=SDL_GetGamepadFromID(id);
            if (pad) {
                if (!pads_.contains(id)) pads_[id].held=snapshot(pad);
                auto& state=pads_[id];
                const auto update=[&](int code,bool held,bool navigation) {
                    if (!valid_diy_pad_input(code)) return;
                    state.held[static_cast<std::size_t>(code)]=held;
                    if (!held) state.blocked[static_cast<std::size_t>(code)]=false;
                    else if (menu_open && (capture || used_by_menu.value_or(navigation))) {
                        state.blocked[static_cast<std::size_t>(code)]=true; cancelled=true;
                    }
                };
                if (axis) {
                    const auto a=static_cast<SDL_GamepadAxis>(e.gaxis.axis);
                    const bool nav=!text && (a==SDL_GAMEPAD_AXIS_LEFTX || a==SDL_GAMEPAD_AXIS_LEFTY);
                    update(pad_axis(a,false),e.gaxis.value < -16000,nav);
                    update(pad_axis(a,true),e.gaxis.value > 16000,nav);
                } else {
                    const auto b=static_cast<SDL_GamepadButton>(e.gbutton.button);
                    const bool nav=text ? (b==SDL_GAMEPAD_BUTTON_SOUTH || b==SDL_GAMEPAD_BUTTON_EAST || b==SDL_GAMEPAD_BUTTON_START ||
                        b==SDL_GAMEPAD_BUTTON_BACK || b==SDL_GAMEPAD_BUTTON_GUIDE) : menu_navigation_button(b);
                    update(pad_button(b),e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN,nav);
                }
            }
        }
        const auto after=levels(s,voice_pad,key_available);
        if (before.key!=after.key) voice_edges_.push_back({false,after.key,safe,cancelled});
        if (before.pad!=after.pad) voice_edges_.push_back({true,after.pad,safe,cancelled});
    }
    void enter_code_input(const Settings& settings, SDL_Gamepad* voice_pad, bool key_available) {
        configure(settings, voice_pad, key_available);
        if (!levels(settings, voice_pad, key_available).key) return;
        blocked_keys_[static_cast<std::size_t>(settings.voice_key)] = true;
        cancel_voice_press(false);
    }

    void opened_by_pad_chord(const Settings& settings, SDL_Gamepad* voice_pad,
                            bool key_available, const SDL_GamepadButtonEvent& event) {
        if (!voice_pad || SDL_GetGamepadID(voice_pad) != event.which) return;
        const int binding = settings.voice_button;
        if (binding != pad_button(SDL_GAMEPAD_BUTTON_BACK) &&
            binding != pad_button(SDL_GAMEPAD_BUTTON_START) &&
            binding != pad_button(static_cast<SDL_GamepadButton>(event.button))) return;
        configure(settings, voice_pad, key_available);
        if (!levels(settings, voice_pad, key_available).pad) return;
        pads_.at(event.which).blocked[static_cast<std::size_t>(binding)] = true;
        cancel_voice_press(true);
    }

    bool voice_down(const Settings& s, SDL_Gamepad* pad,bool key_available=true) {
        configure(s,pad,key_available); return levels(s,pad,key_available).down();
    }
    template<class Shortcut>
    bool voice_update(Shortcut& shortcut,const Settings& s,SDL_Gamepad* pad,bool key_available,
                      bool allowed,bool toggle,uint64_t room) {
        configure(s,pad,key_available);
        const auto held=levels(s,pad,key_available);
        auto previous=last_levels_;
        if (reset_voice_) {
            // Prime selection-time state before replaying subsequent edges, including the first short tap.
            previous=reset_levels_;
            shortcut.update(false,previous.down(),toggle,room);
            shortcut.update(allowed,previous.down(),toggle,room);
            reset_voice_=false;
        } else if (toggle!=last_toggle_ || room!=last_room_) {
            voice_edges_.clear();
            previous=held;
        }
        for (const auto& edge:voice_edges_) {
            const bool eligible=allowed && edge.safe;
            const bool was_down=previous.down();
            (edge.controller ? previous.pad : previous.key)=edge.down;
            if (was_down==previous.down()) continue;
            shortcut.update(eligible,was_down,toggle,room);
            if (eligible && edge.cancelled) shortcut.cancel_press();
            else shortcut.update(eligible,previous.down(),toggle,room);
        }
        voice_edges_.clear();
        shortcut.update(allowed,previous.down(),toggle,room);
        const bool result=shortcut.update(allowed,held.down(),toggle,room);
        last_levels_=held;
        last_toggle_=toggle;
        last_room_=room;
        return result;
    }
};
} // namespace tools
