#include "test.hpp"
#include "ui/menu.hpp"
#include "voice_playback.hpp"
#include "live_menu.hpp"
#include "voice_volume_menu.hpp"
#include "settings.hpp"
#include <RmlUi/Core.h>
#include <array>
#include <string_view>

int main() {
    if (!SDL_Init(SDL_INIT_VIDEO)) { std::fprintf(stderr,"%s\n",SDL_GetError()); SDL_Quit(); return 77; }
    const auto settings_file=std::filesystem::temp_directory_path()/
        ("voice-volume-"+std::to_string(SDL_GetPerformanceCounter())+".ini");
    CHECK_EQ(tools::Settings::defaults().voice_key, SDL_SCANCODE_B);
    CHECK_EQ(tools::load_settings(settings_file).voice_key, SDL_SCANCODE_B);
    { std::ofstream file(settings_file);file<<"voice_key = "<<int(SDL_SCANCODE_F4)<<"\n"; }
    auto migrated=tools::load_settings(settings_file);
    CHECK_EQ(migrated.voice_key, SDL_SCANCODE_B);
    CHECK(tools::save_settings(settings_file,migrated));
    CHECK_EQ(tools::load_settings(settings_file).voice_key, SDL_SCANCODE_B);
    migrated.voice_key=SDL_SCANCODE_F4; // explicitly chosen after upgrading
    CHECK(tools::save_settings(settings_file,migrated));
    CHECK_EQ(tools::load_settings(settings_file).voice_key, SDL_SCANCODE_F4);
    { std::ofstream file(settings_file);file<<"voice_key = "<<int(SDL_SCANCODE_T)<<"\n"; }
    CHECK_EQ(tools::load_settings(settings_file).voice_key, SDL_SCANCODE_T);
    { std::ofstream file(settings_file);file<<"voice_key = 0\n"; }
    CHECK_EQ(tools::load_settings(settings_file).voice_key, 0);
    std::filesystem::remove(settings_file);
    CHECK_EQ(tools::load_settings(settings_file).voice_volume,250); // missing config uses the new baseline
    { std::ofstream file(settings_file);file<<"voice_volume = 250\n"; }
    auto saved=tools::load_settings(settings_file);
    CHECK_EQ(saved.voice_volume,250);CHECK_EQ(tools::VoicePlayback::display(saved.voice_volume),100);
    CHECK(tools::save_settings(settings_file,saved));
    CHECK_EQ(tools::load_settings(settings_file).voice_volume,250); // actual value survives a save/reload
    { std::ofstream file(settings_file);file<<"voice_volume = 1000\n"; }
    CHECK_EQ(tools::load_settings(settings_file).voice_volume,500); // new requested ceiling
    CHECK(tools::load_settings(settings_file).menu_language == ui::MenuLanguage::english);
    saved.menu_language = ui::MenuLanguage::traditional_chinese;
    CHECK(tools::save_settings(settings_file, saved));
    CHECK(tools::load_settings(settings_file).menu_language == ui::MenuLanguage::traditional_chinese);
    { std::ofstream file(settings_file); file << "menu_language = unknown\n"; }
    CHECK(tools::load_settings(settings_file).menu_language == ui::MenuLanguage::english);
    std::filesystem::remove(settings_file);
    auto* window=SDL_CreateWindow("Voice menu verification",920,720,SDL_WINDOW_HIDDEN);
    auto* device=SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL|SDL_GPU_SHADERFORMAT_SPIRV,false,nullptr);
    if (!window||!device) {
        if(device)SDL_DestroyGPUDevice(device);if(window)SDL_DestroyWindow(window);SDL_Quit();return 77;
    }
    {
        ui::Menu menu; CHECK(menu.init(device,window));
        bool enabled=true; int actual=250, normal=100;
        ui::MenuPage page{"Sound","",{}};
        page.items.push_back({"Voice chat","",[&]{return enabled?"On":"Off";},[&](int){enabled=!enabled;}});
        ui::MenuItem mode{"Voice mode","",[]{return "Hold";},[](int){}};
        mode.disabled_when=[&]{return !enabled;};page.items.push_back(mode);
        page.items.push_back(tools::voice_volume_item(actual,[&]{return enabled;},[]{}));
        page.items.push_back({"Volume","",[&]{return std::to_string(normal)+"%";},[&](int d){normal=std::clamp(normal+10*d,0,100);}});
        menu.open(page);
        auto* context=Rml::GetContext("menu");
        int w=0,h=0;SDL_GetWindowSizeInPixels(window,&w,&h);
        context->SetDensityIndependentPixelRatio(static_cast<float>(h)/720);context->Update();
        Rml::ElementDocument* doc=nullptr;
        for(int i=0;i<context->GetNumDocuments();++i)if(context->GetDocument(i)->GetElementById("rows")){doc=context->GetDocument(i);break;}
        CHECK(doc);if(!doc)return 3;
        const auto key=[&](SDL_Scancode code){
            SDL_Event e{};e.type=SDL_EVENT_KEY_DOWN;e.key.scancode=code;menu.handle_event(e);
            e.type=SDL_EVENT_KEY_UP;menu.handle_event(e);context->Update();
        };
        const auto label=[&](int row){Rml::ElementList values;doc->GetElementById("r"+std::to_string(row))->GetElementsByClassName(values,"value");return values.front()->GetInnerRML();};
        CHECK(label(2).find("100%")!=std::string::npos);
        key(SDL_SCANCODE_DOWN);key(SDL_SCANCODE_DOWN);key(SDL_SCANCODE_RIGHT);
        CHECK_EQ(actual,275);CHECK(label(2).find("110%")!=std::string::npos);
        SDL_Event pad{};pad.type=SDL_EVENT_GAMEPAD_BUTTON_DOWN;pad.gbutton.button=SDL_GAMEPAD_BUTTON_DPAD_LEFT;
        menu.handle_event(pad);pad.type=SDL_EVENT_GAMEPAD_BUTTON_UP;menu.handle_event(pad);CHECK_EQ(actual,250);
        SDL_Event axis{};axis.type=SDL_EVENT_GAMEPAD_AXIS_MOTION;axis.gaxis.axis=SDL_GAMEPAD_AXIS_LEFTX;axis.gaxis.value=20000;
        menu.handle_event(axis);axis.gaxis.value=0;menu.handle_event(axis);CHECK_EQ(actual,275);
        actual=500;menu.refresh();key(SDL_SCANCODE_RIGHT);CHECK_EQ(actual,500); // keyboard stops at upper end
        actual=0;menu.refresh();key(SDL_SCANCODE_LEFT);CHECK_EQ(actual,0);
        const auto click_arrow=[&](int row,bool left){
            context->Update();Rml::ElementList arrows;
            doc->GetElementById("r"+std::to_string(row))->GetElementsByClassName(arrows,"arrow");CHECK_EQ(arrows.size(),std::size_t(2));
            auto* arrow=arrows[left?0:1];const auto p=arrow->GetAbsoluteOffset();const auto size=arrow->GetBox().GetSize();
            const float density=SDL_GetWindowPixelDensity(window);
            SDL_Event e{};e.type=SDL_EVENT_MOUSE_MOTION;e.motion.x=(p.x+size.x*.5f)/density;e.motion.y=(p.y+size.y*.5f)/density;menu.handle_event(e);
            e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;e.button.button=SDL_BUTTON_LEFT;menu.handle_event(e);
            e.type=SDL_EVENT_MOUSE_BUTTON_UP;menu.handle_event(e);context->Update();
        };
        // Match Volume's existing mouse end-wrap behavior exactly.
        click_arrow(2,true);CHECK_EQ(actual,500);click_arrow(2,false);CHECK_EQ(actual,0);
        click_arrow(3,false);CHECK_EQ(normal,0);click_arrow(3,true);CHECK_EQ(normal,100);
        const auto slider_at=[&](float share, Rml::EventId event=Rml::EventId::Mousedown) {
            context->Update();Rml::ElementList bars;
            doc->GetElementById("r2")->GetElementsByClassName(bars,"slider");CHECK_EQ(bars.size(),std::size_t(1));
            const auto pos=bars.front()->GetAbsoluteOffset(Rml::BoxArea::Border);
            const float width=bars.front()->GetBox().GetSize(Rml::BoxArea::Border).x;
            Rml::Dictionary parameters;parameters["mouse_x"]=pos.x+width*share;
            bars.front()->DispatchEvent(event,parameters);context->Update();
        };
        slider_at(.5f);CHECK_EQ(actual,250);CHECK(label(2).find("100%")!=std::string::npos);
        slider_at(0.f);CHECK_EQ(actual,0);
        slider_at(1.f);CHECK_EQ(actual,500);
        slider_at(.63f);CHECK_EQ(actual,313); // display 125%, actual gain rounded to 313%
        slider_at(.5f);CHECK_EQ(actual,250);
        Rml::ElementList ranges;doc->GetElementsByTagName(ranges,"input");CHECK(ranges.empty());
        enabled=false;menu.refresh();context->Update();const int before=actual;
        click_arrow(2,false);CHECK_EQ(actual,before);
        slider_at(1.f);CHECK_EQ(actual,before);
        CHECK(doc->GetElementById("r1")->IsClassSet("dim"));CHECK(doc->GetElementById("r2")->IsClassSet("dim"));
        key(SDL_SCANCODE_UP);CHECK(doc->GetElementById("r0")->IsClassSet("selected"));
        key(SDL_SCANCODE_DOWN);CHECK(doc->GetElementById("r3")->IsClassSet("selected"));
        int streams_started = 0;
        menu.open({"Live test", {}, {{"Live stream", {}, {}, {}, [&] {
            menu.push(tools::confirm_live_stream([&] { ++streams_started; menu.close(); }, [&] { menu.pop(); }));
        }}}});
        key(SDL_SCANCODE_RETURN);
        CHECK_EQ(menu.top_name(), std::string("Start live stream?"));
        CHECK_EQ(streams_started, 0);
        key(SDL_SCANCODE_RETURN); // Back is selected on open.
        CHECK_EQ(menu.top_name(), std::string("Live test"));
        CHECK_EQ(streams_started, 0);
        key(SDL_SCANCODE_RETURN);
        key(SDL_SCANCODE_ESCAPE);
        CHECK_EQ(menu.top_name(), std::string("Live test"));
        CHECK_EQ(streams_started, 0);
        key(SDL_SCANCODE_RETURN);
        key(SDL_SCANCODE_UP);
        key(SDL_SCANCODE_RETURN);
        CHECK_EQ(streams_started, 1);

        tools::LiveArtOptions artwork;
        std::function<ui::MenuPage()> art_page;
        art_page = [&] { return tools::live_art_settings_page(artwork, [] {}, [&] { menu.replace(art_page()); }, [](int seconds) { return std::to_string(seconds) + " s"; }); };
        menu.open(art_page());
        CHECK_EQ(art_page().items.size(), std::size_t(1));
        key(SDL_SCANCODE_RIGHT);
        CHECK(artwork.mode == tools::LiveArtMode::slideshow);
        CHECK_EQ(art_page().items.size(), std::size_t(2));
        key(SDL_SCANCODE_DOWN);
        key(SDL_SCANCODE_RIGHT);
        CHECK_EQ(artwork.seconds, 6);
        key(SDL_SCANCODE_UP);
        key(SDL_SCANCODE_RIGHT);
        CHECK(artwork.mode == tools::LiveArtMode::gif);
        CHECK_EQ(art_page().items.size(), std::size_t(1));
        saved.live_art[0] = artwork;
        saved.live_art[4] = {tools::LiveArtMode::gif, 11};
        CHECK(tools::save_settings(settings_file, saved));
        const auto profiles = tools::load_settings(settings_file).live_art;
        CHECK(profiles[4].mode == tools::LiveArtMode::gif);
        CHECK_EQ(profiles[4].seconds, 11);
        CHECK(profiles[3].mode == tools::LiveArtMode::single);
        const auto restored_artwork = tools::load_settings(settings_file).live_art[0];
        CHECK(restored_artwork.mode == tools::LiveArtMode::gif);
        CHECK_EQ(restored_artwork.seconds, 6);
        std::filesystem::remove(settings_file);

        // Four complete seat rows, long account labels and existing connection/mode fields.
        for(const auto dimensions : {Rml::Vector2i{960,720},Rml::Vector2i{1280,720},Rml::Vector2i{1920,1080}}) {
            context->SetDimensions(dimensions);context->SetDensityIndependentPixelRatio(static_cast<float>(dimensions.y)/720);
            std::vector<ui::NetRow> seats(4);
            for(int i=0;i<4;++i){auto& r=seats[i];r.seat=std::to_string(i+1)+"P";r.name="ORIGINAL PLAYER";r.account_name=std::string(32,'W');r.ms=999;r.bars=4;r.edition="DIY Game Lab 0.2.5";r.mode="LAN · ALL BOARDS · WAIT · AUTO 0";r.voice=ui::NetRow::Voice::speaking;}
            menu.set_net_brand("0.2.5");menu.set_net(seats,"HOST / ROOM TEST");context->Update();
            Rml::ElementDocument* overlay=nullptr;for(int i=0;i<context->GetNumDocuments();++i)if(context->GetDocument(i)->GetElementById("net"))overlay=context->GetDocument(i);
            CHECK(overlay);if(overlay){CHECK(overlay->GetInnerRML().find("DIY Game Lab")!=std::string::npos);CHECK(overlay->GetInnerRML().find("Test Version")==std::string::npos);CHECK(overlay->GetElementById("netbrand"));auto* brand=overlay->GetElementById("netbrand");const auto bp=brand->GetAbsoluteOffset(),bs=brand->GetBox().GetSize();CHECK(bp.x>=0);CHECK(bp.x+bs.x<=dimensions.x+1);CHECK(bp.y+bs.y<=overlay->GetElementById("net")->GetAbsoluteOffset().y);Rml::ElementList labels,rows,badges;overlay->GetElementsByClassName(labels,"account-name");overlay->GetElementsByClassName(rows,"seat");overlay->GetElementsByClassName(badges,"badges");CHECK_EQ(labels.size(),std::size_t(4));CHECK_EQ(rows.size(),std::size_t(4));CHECK_EQ(badges.size(),std::size_t(4));
                for (std::size_t i = 0; i < labels.size() && i < rows.size() && i < badges.size(); ++i) {
                    auto* account = labels[i];
                    const auto pos = account->GetAbsoluteOffset(), size = account->GetBox().GetSize();
                    CHECK_EQ(account->GetInnerRML(), "[" + std::string(32, 'W') + "]");
                    CHECK(account->GetScrollWidth() <= size.x + 1);
                    CHECK(pos.x >= 0 && pos.x + size.x <= static_cast<float>(dimensions.x) + 1);
                    CHECK(pos.y >= rows[i]->GetAbsoluteOffset().y + rows[i]->GetBox().GetSize().y - 1);
                    CHECK(pos.y + size.y <= badges[i]->GetAbsoluteOffset().y + 1);
                    CHECK(pos.y + size.y <= static_cast<float>(dimensions.y));
                }
                CHECK(overlay->GetInnerRML().find("ORIGINAL PLAYER")!=std::string::npos);CHECK(overlay->GetInnerRML().find("AUTO 0")!=std::string::npos);
            }
            seats[0].account_name="<private&name>";menu.set_net(seats,"HOST");context->Update();if(overlay)CHECK(overlay->GetInnerRML().find("<private&name>")==std::string::npos);
            seats[0].look = ui::NetRow::Look::you;
            seats[0].friendly_fire = ui::NetRow::FriendlyFire{3, 0};
            seats[1].friendly_fire = ui::NetRow::FriendlyFire{0, 0};
            seats[2].friendly_fire = ui::NetRow::FriendlyFire{2, 0};
            seats[3].friendly_fire = ui::NetRow::FriendlyFire{1234, 12};
            menu.set_net(seats, "HOST / ROOM TEST");
            context->Update();
            if (overlay) {
                const float width = static_cast<float>(dimensions.x);
                Rml::ElementList rows;
                overlay->GetElementsByClassName(rows, "seat");
                CHECK_EQ(rows.size(), std::size_t(4));
                const std::array<std::string_view, 4> hits{"3", "0", "2", "1234"};
                const std::array<std::string_view, 4> kos{"0", "0", "0", "12"};
                for (std::size_t i = 0; i < rows.size() && i < hits.size(); ++i) {
                    auto* row = rows[i];
                    CHECK(row->GetNumChildren() >= 5);
                    if (row->GetNumChildren() < 5) continue;
                    CHECK_EQ(row->GetChild(0)->GetAttribute<Rml::String>("src", ""), "friendly-hit.png");
                    CHECK_EQ(row->GetChild(1)->GetInnerRML(), hits[i]);
                    CHECK_EQ(row->GetChild(2)->GetAttribute<Rml::String>("src", ""), "friendly-ko.png");
                    CHECK_EQ(row->GetChild(3)->GetInnerRML(), kos[i]);
                    CHECK(row->GetChild(4)->IsClassSet("p"));
                    CHECK(row->GetAbsoluteOffset().x >= 0);
                    CHECK(row->GetAbsoluteOffset().x + row->GetBox().GetSize().x <= width + 1);
                    for (int j = 0; j < 4; ++j) {
                        auto* field = row->GetChild(j);
                        CHECK(field->GetBox().GetSize().x > 0);
                        CHECK(field->GetAbsoluteOffset().x >= 0);
                        CHECK(field->GetAbsoluteOffset().x + field->GetBox().GetSize().x <= row->GetChild(j+1)->GetAbsoluteOffset().x + 1);
                    }
                }
            }
            seats[0].name = "測試テスト";
            seats[1].name = std::string(24, 'W');
            seats[2].name = "abcdefghijklmnopqrstuvwx";
            menu.set_net(seats, "HOST / ROOM TEST");
            context->Update();
            if (overlay) {
                Rml::ElementList names;
                overlay->GetElementsByClassName(names, "name");
                CHECK_EQ(names.size(), std::size_t(4));
                if (names.size() == 4) {
                    CHECK_EQ(names[0]->GetInnerRML(), "測試テスト");
                    CHECK_EQ(names[1]->GetInnerRML(), std::string(24, 'W'));
                    CHECK_EQ(names[2]->GetInnerRML(), "abcdefghijklmnopqrstuvwx");
                    const auto width = static_cast<float>(dimensions.x);
                    const auto height = static_cast<float>(dimensions.y);
                    CHECK(names[1]->GetBox().GetSize().x <= std::min(312.0f * height / 720.0f, width * 0.28f) + 1);
                }
            }
            // A short account stays inline, before the full display name.
            seats[0].account_name = "DIY";
            menu.set_net(seats, "HOST / ROOM TEST");
            context->Update();
            if (overlay) {
                Rml::ElementList rows;
                overlay->GetElementsByClassName(rows, "seat");
                CHECK_EQ(rows.size(), std::size_t(4));
                if (!rows.empty()) {
                    Rml::ElementList accounts;
                    rows.front()->GetElementsByClassName(accounts, "account-name");
                    CHECK_EQ(accounts.size(), std::size_t(1));
                    if (!accounts.empty()) CHECK_EQ(accounts.front()->GetInnerRML(), "[DIY]");
                }
            }
            seats.clear();
            menu.set_net(seats, "");
            context->Update();
            if (overlay) CHECK(overlay->GetElementById("net")->GetInnerRML().empty());
        }
        // The live player list must not intercept input. Refreshing a page
        // during a press must keep its target until the mouse is released.
        int clicked = 0;
        menu.open({"Room", {}, {{"Remove player", {}, {}, {}, [&] { ++clicked; }}}});
        menu.set_net({ui::NetRow{}}, "HOST");
        auto point_at = [&](Rml::Element* element, SDL_MouseID mouse) {
            context->Update();
            const auto at = element->GetAbsoluteOffset() + element->GetBox().GetSize() * 0.5f;
            const float density = SDL_GetWindowPixelDensity(window);
            SDL_Event motion{};
            motion.type = SDL_EVENT_MOUSE_MOTION;
            motion.motion.which = mouse;
            motion.motion.x = at.x / density;
            motion.motion.y = at.y / density;
            menu.handle_event(motion);
        };
        auto button = [&](SDL_EventType type, SDL_MouseID mouse) {
            SDL_Event event{};
            event.type = type;
            event.button.which = mouse;
            event.button.button = SDL_BUTTON_LEFT;
            event.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            menu.handle_event(event);
        };
        point_at(doc->GetElementById("r0"), 0);
        button(SDL_EVENT_MOUSE_BUTTON_DOWN, 0);
        menu.refresh();
        context->Update();
        button(SDL_EVENT_MOUSE_BUTTON_UP, 0);
        CHECK_EQ(clicked, 1);

        std::string room_code;
        ui::MenuPage join{"Join by code"};
        join.code = std::make_shared<ui::CodeInput>();
        join.code->alphabet = "AB";
        join.code->length = 1;
        join.code->min_length = 1;
        join.code->done = [&](const auto& value) { room_code = value; };
        menu.open(std::move(join));
        context->Update();
        auto* letter = doc->GetElementById("k1");
        CHECK(letter);
        if (letter) {
            point_at(letter, SDL_TOUCH_MOUSEID);
            button(SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_TOUCH_MOUSEID);
            menu.refresh();
            button(SDL_EVENT_MOUSE_BUTTON_UP, SDL_TOUCH_MOUSEID);
            key(SDL_SCANCODE_RETURN);
            CHECK_EQ(room_code, "B");
        }

        menu.open({"Network play"});
        CHECK(!SDL_TextInputActive(window));
        ui::MenuPage private_room{"Join by code"};
        private_room.code = std::make_shared<ui::CodeInput>();
        const auto code = private_room.code;
        code->alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
        code->done = [&](const std::string& value) { room_code = value; };
        menu.push(std::move(private_room));
        CHECK(SDL_TextInputActive(window));

        auto type = [&](const char* characters) {
            SDL_Event event{};
            event.type = SDL_EVENT_TEXT_INPUT;
            event.text.text = characters;
            CHECK(menu.handle_event(event));
        };
        SDL_Event digit{};
        digit.type = SDL_EVENT_KEY_DOWN;
        digit.key.scancode = SDL_SCANCODE_2;
        digit.key.key = 0x00E9; // French AZERTY key whose Shift modifier produces 2
        digit.key.mod = SDL_KMOD_LSHIFT;
        CHECK(menu.handle_event(digit));
        type("2");
        key(SDL_SCANCODE_A);
        type("aO0i1-"); // only A is in this room code's alphabet
        CHECK_EQ(code->text, "2A");
        key(SDL_SCANCODE_BACKSPACE);
        CHECK_EQ(code->text, "2");
        type("bc3456");
        key(SDL_SCANCODE_KP_ENTER);
        CHECK_EQ(room_code, "2BC345");

        key(SDL_SCANCODE_DELETE);
        CHECK(code->text.empty());
        key(SDL_SCANCODE_ESCAPE);
        CHECK(!SDL_TextInputActive(window));
        auto language = ui::MenuLanguage::english;
        menu.open({"Display", {}, {
            {"Language / 語言", "Choose the menu language.",
                [&] { return language == ui::MenuLanguage::english ? "English" : "繁體中文"; },
                [&](int) {
                    language = language == ui::MenuLanguage::english ? ui::MenuLanguage::traditional_chinese
                                                                     : ui::MenuLanguage::english;
                    menu.set_language(language);
                }},
            {"Back", {}, [] { return "Off"; }},
            {std::string("Back"), {}, [] { return std::string("Off"); }}, // A room or player name can be the same as a built-in label.
        }});
        const auto contains = [&](const char* id, const char* text) {
            return doc->GetElementById(id)->GetInnerRML().find(text) != std::string::npos;
        };
        CHECK(contains("title", "PAUSED"));
        CHECK(contains("r0", "English"));
        key(SDL_SCANCODE_RIGHT);
        CHECK(contains("title", "暫停"));
        CHECK(contains("r0", "繁體中文"));
        CHECK(contains("r1", "返回"));
        CHECK(contains("r2", "Back"));
        CHECK(contains("r1", "關閉"));
        CHECK(contains("r2", "Off"));
        CHECK(contains("r0", "語言"));
        CHECK(!contains("r0", "Language"));
        CHECK_EQ(menu.format("Unblock {}", "Off"), std::string("解除封鎖 Off"));
        CHECK_EQ(menu.status_text("Can't join: Device disconnected"), std::string("未能加入：Device disconnected"));
        menu.push({menu.format_title("Report #{}", 12)});
        CHECK_EQ(menu.top_name(), std::string("Report #12"));
        CHECK(contains("crumb", "報告 #12"));
        menu.pop();
        CHECK(contains("note", "選擇選單語言"));
        CHECK(doc->GetElementById("r0")->IsClassSet("selected"));
        CHECK_EQ(menu.top_name(), std::string("Display"));
        SDL_Event language_pad{};
        language_pad.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        language_pad.gbutton.button = SDL_GAMEPAD_BUTTON_DPAD_LEFT;
        CHECK(menu.handle_event(language_pad));
        CHECK(contains("title", "PAUSED"));
        CHECK(contains("r1", "Back"));
        CHECK(doc->GetElementById("r0")->IsClassSet("selected"));

        // The integrated room roster keeps names literal and localizes its UI/help.
        menu.set_language(ui::MenuLanguage::traditional_chinese);
        ui::MenuItem room{std::string("Back"), "Full: watch it."};
        room.room_access_label = menu.translate("All compatible versions");
        room.room_players = {menu.translate("Host") + " · Off [DIY Game Lab 0.2.99]",
                             "2P · Back [DIY Game Lab 0.2.95]"};
        menu.open({"Join a game", {}, {std::move(room)}});
        CHECK(contains("r0", "Back"));
        CHECK(contains("r0", "所有相容版本"));
        CHECK(contains("note", "房主"));
        CHECK(contains("note", "Off"));
        CHECK(contains("note", "2P · Back"));
        CHECK(contains("note", menu.translate("Full: watch it.").c_str()));
        CHECK(doc->GetElementById("rows")->IsClassSet("room-roster"));
        CHECK(doc->GetElementById("note")->IsClassSet("room-roster"));
        menu.open({"Display", {}, {{"Back"}}});
        CHECK(!doc->GetElementById("rows")->IsClassSet("room-roster"));
        CHECK(!doc->GetElementById("note")->IsClassSet("room-roster"));
        menu.shutdown();
    }
    SDL_DestroyGPUDevice(device);SDL_DestroyWindow(window);SDL_Quit();
    return test::failures()==0?0:1;
}
