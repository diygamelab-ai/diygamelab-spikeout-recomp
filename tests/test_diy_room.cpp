#include "test.hpp"
#include "net/direct.hpp"
#include "net/session.hpp"
#include "net/update.hpp"
#include <chrono>
#include <thread>
using namespace net;
using namespace std::chrono_literals;
template<class F> bool until(F f) {const auto end=std::chrono::steady_clock::now()+5s;do{if(f())return true;std::this_thread::sleep_for(10ms);}while(std::chrono::steady_clock::now()<end);return false;}
GameInfo info(Session& host){GameInfo g;g.session=host.session_id();g.build=42;g.name="host";g.seats=3;g.taken=1;g.host={0x7f000001u,host.port()};return g;}
int main(){
 {
  Session host({}, 42), browser({}, 42), player({}, 42);
  host.set_diy_version("0.2.96");
  CHECK(host.host("host", 3));
  CHECK(browser.listen());
  auto room = info(host);
  room.candidates = {room.host};
  const Address browser_address{0x7f000001u, browser.port()};
  const auto no_reply = [&] {
   const auto end = std::chrono::steady_clock::now() + 250ms;
   do {
    if (browser.poll_host_version()) return false;
    std::this_thread::sleep_for(10ms);
   } while (std::chrono::steady_clock::now() < end);
   return true;
  };

  host.allow_host_version_preview(true);
  CHECK(browser.request_host_version(room));
  CHECK(no_reply()); // A room code or session ID alone cannot elicit a reply.
  host.expect({browser_address});
  host.allow_host_version_preview(false);
  CHECK(browser.request_host_version(room));
  CHECK(no_reply()); // A room that is not listed cannot disclose its version.
  host.allow_host_version_preview(true);
  CHECK(browser.request_host_version(room));
  CHECK(until([&] { return browser.poll_host_version() == std::optional<std::string>("0.2.96"); }));
  CHECK_EQ(host.room_players().size(), std::size_t(1));
  CHECK_EQ(host.watching(), std::size_t(0));
  CHECK(!browser.greeted());
  CHECK(player.join(room, "ordinary"));
  CHECK(until([&] { return player.greeted() && host.room_players().size() == 2; }));
 }

 {Session host({},42),guest({},42),legacy({},42);host.set_diy_version("0.2.5");guest.set_diy_version("0.2.6");CHECK(host.host("host",3));
  CHECK(guest.join(info(host),"guest"));CHECK(until([&]{return guest.greeted();}));
  CHECK(legacy.join(info(host),"ordinary"));CHECK(until([&]{return legacy.greeted();}));
  CHECK(until([&]{return guest.seats()[0].diy_version=="0.2.5" && host.seats()[1].diy_version=="0.2.6";}));
  CHECK(host.seats()[2].diy_version.empty());CHECK(!guest.voice_only());CHECK(guest.seats()[0].voice_capable);
 }
 {Session host({},42),legacy({},42),versionOnly({},42),voice({},42);host.set_diy_version("0.2.5");versionOnly.set_diy_version("0.2.5",false);voice.set_diy_version("0.2.5");CHECK(host.host("voice room",3,true));
  CHECK(legacy.join(info(host),"ordinary"));CHECK(until([&]{return !legacy.join_refusal().empty();}));CHECK(!legacy.greeted());CHECK_EQ(legacy.join_refusal(),std::string("DIY Game Lab version required."));
  CHECK(versionOnly.join(info(host),"no voice"));CHECK(until([&]{return !versionOnly.join_refusal().empty();}));CHECK(!versionOnly.greeted());
  CHECK(voice.join(info(host),"signed out voice"));CHECK(until([&]{return voice.greeted()&&voice.voice_only();}));
  CHECK_EQ(host.room_players().size(),std::size_t(2));
 }
 {Session host({},42),guest({},42);guest.set_diy_version("0.2.5");CHECK(host.host("ordinary host",2));CHECK(guest.join(info(host),"DIY"));CHECK(until([&]{return guest.greeted();}));CHECK(guest.seats()[0].diy_version.empty());}
 {Session host({},42),watcher({},42);host.set_diy_version("0.2.5");watcher.set_diy_version("0.2.5");CHECK(host.host("watch host",2,true));CHECK(watcher.watch(info(host),"watcher"));CHECK(until([&]{return watcher.greeted()&&watcher.seats()[0].diy_version=="0.2.5";}));std::this_thread::sleep_for(1200ms);CHECK_EQ(watcher.seats()[0].diy_version,std::string("0.2.5"));}
 {Session s({},42);s.set_diy_version("<invalid>");CHECK(s.diy_version().empty());}
 {
  Session host({}, 42), guest({}, 42), late({}, 42);
  CHECK(host.host("report host", 3));
  CHECK(guest.join(info(host), "report guest"));
  CHECK(until([&] { return host.ready_players() == 2; }));
  CHECK_EQ(guest.report_round(0), 0u);
  host.start(StartInfo{});
  CHECK(until([&] { return guest.running() && guest.report_round(0) == 1; }));
  host.begin_next_report_round(1200);
  host.begin_next_report_round(1200); // Repeated observation of the same boundary.
  CHECK(until([&] { return guest.report_round(1200) == 2; }));
  CHECK_EQ(host.report_round(1199), 1u);
  CHECK_EQ(guest.report_round(1199), 1u);
  CHECK(late.join(info(host), "late report guest"));
  CHECK(until([&] { return late.report_round(1200) == 2; }));
  CHECK_EQ(late.report_round(1199), 0u); // It was never sent the earlier round.
  CHECK_EQ(guest.session_id(), late.session_id());
  CHECK_EQ(host.session_id(), late.session_id());
 }
 {
  Session host({}, 42), guest({}, 42);
  CHECK(host.host("ordinary host", 2));
  CHECK(guest.join(info(host), "Guest"));
  CHECK(until([&] { return guest.greeted(); }));
  host.set_display_name("測試テスト");
  CHECK(until([&] { return guest.seats()[0].display_name == "測試テスト"; }));
  host.set_display_name("");
  CHECK(until([&] { return guest.seats()[0].display_name.empty(); }));
  CHECK_EQ(guest.seats()[0].name, std::string("ordinary host"));
 }
 {
  DirectRoom host(42), guest(42);
  CHECK(host.host("ordinary host", 2));
  CHECK(guest.join(host.view().host, "Guest"));
  CHECK(until([&] { return guest.view().my_seat == 1; }));
  host.set_display_name("測試テスト");
  CHECK(until([&] { return guest.view().seat[0].display_name == "測試テスト"; }));
  host.set_display_name("");
  CHECK(until([&] { return guest.view().seat[0].display_name.empty(); }));
  CHECK_EQ(guest.view().seat[0].name, std::string("ordinary host"));
 }
 // A legacy Arcade Link peer omits the optional capability suffix.
 {
  DirectRoom host(42), legacy(42), diy(42, {}, true);
  CHECK(host.host("open", 3));
  const Address address{0x7f000001u, host.port()};
  CHECK(legacy.join(address, "ordinary"));
  CHECK(diy.join(address, "DIY"));
  CHECK(until([&] { return legacy.view().my_seat != 0xFF && diy.view().my_seat != 0xFF; }));
 }
 for (const bool by_candidates : {false, true}) {
  DirectRoom host(42, {}, true), legacy(42), diy(42, {}, true);
  CHECK(host.host("restricted", 2, 0, true));
  const Address address{0x7f000001u, host.port()};
  const auto join = [&](DirectRoom& peer, const char* name) {
   return by_candidates ? peer.join(std::vector<Address>{address}, name) : peer.join(address, name);
  };
  CHECK(join(legacy, "ordinary"));
  CHECK(until([&] { return !legacy.view().ended.empty(); }));
  CHECK_EQ(legacy.view().ended, std::string("DIY Game Lab version required."));
  CHECK_EQ(legacy.view().my_seat, 0xFF);
  CHECK(!host.view().seat[1].present);
  CHECK(join(diy, "DIY signed out"));
  CHECK(until([&] { return diy.view().my_seat == 1; }));
 }
 {
  DirectRoom host(42), wrong(42), bot(42);
  CHECK(host.host("arcade bots", 2));
  auto room = host.view();
  CHECK(wrong.join(room.host, "wrong room", room.id ^ 1));
  CHECK(until([&] { return wrong.view().ended == "the Arcade Link room changed"; }));
  CHECK(!host.view().seat[1].present);
  CHECK(bot.join(room.host, "Bot", room.id));
  CHECK(until([&] { return bot.view().my_seat == 1; }));
  CHECK_EQ(bot.view().id, room.id);
  CHECK_EQ(host.view().seat[1].name, std::string("Bot"));
 }
 {
  DirectRoom host(42), guest(42);
  CHECK(host.host("preview host", 2));
  CHECK(guest.join({0x7f000001u, host.port()}, "preview guest"));
  CHECK(until([&] { return guest.view().my_seat == 1; }));
  guest.set_ready(true);
  host.set_ready(true);
  CHECK(until([&] { return host.can_start(); }));
  CHECK(host.start());
  CHECK(until([&] { return guest.started(); }));
  CHECK(!guest.live_preview_wanted());
  host.request_live_previews(true);
  CHECK(until([&] { return guest.live_preview_wanted(); }));
  std::vector<uint8_t> frame(DirectRoom::kLivePreviewBytes);
  for (std::size_t i = 0; i < frame.size(); ++i) frame[i] = static_cast<uint8_t>(i);
  guest.submit_live_preview(frame);
  DirectRoom::LivePreviews received;
  CHECK(until([&] { received = host.take_live_previews(); return !received[1].empty(); }));
  CHECK(received[1] == frame);
  CHECK(received[0].empty());
  host.request_live_previews(false);
  CHECK(until([&] { return !guest.live_preview_wanted(); }));
 }
 {
  Session host({}, 42), removed({}, 42), remaining({}, 42);
  host.set_diy_version(kVersion);
  remaining.set_diy_version(kVersion);
  CHECK(host.host("host", 3));
  CHECK(removed.join(info(host), "Bot"));
  CHECK(until([&] { return removed.greeted(); }));
  CHECK(remaining.join(info(host), "remaining"));
  CHECK(until([&] { return host.ready_players() == 3; }));
  host.start(StartInfo{});
  CHECK(until([&] { return removed.running() && remaining.running(); }));
  for (uint64_t frame = 0; frame < 25; ++frame) {
    host.local_input(frame, {});
    removed.local_input(frame, {});
    remaining.local_input(frame, {});
  }
  CHECK(until([&] { return host.inputs_known(1) == 25 && remaining.inputs_known(1) == 25; }));
  const auto player = host.damage_players()[1].player;
  CHECK(!host.remove_player(1, player ^ 1));
  CHECK(!remaining.remove_player(1, player));
  CHECK(host.remove_player(1, player));
  CHECK(until([&] { return removed.removed_by_host() &&
                           host.seats()[1].state == Session::SeatView::State::gone &&
                           remaining.seats()[1].state == Session::SeatView::State::gone; }));
  for (uint64_t frame = 25; frame < 55; ++frame) {
    host.local_input(frame, {});
    remaining.local_input(frame, {});
  }
  CHECK(until([&] { return remaining.inputs_known(0) == 55 && remaining.inputs_known(1) >= 55 &&
                           host.inputs_known(2) == 55; }));
  CHECK(!host.fresh_cabinet(1));
  CHECK(!host.reserve_bot_replacement(1, "Bot"));

  // A departing fighter must be absent from the host's game and its old
  // cabinet must reach attract mode before a fresh occupant is admitted.
  Session early({}, 42), replacement({}, 42);
  CHECK(early.join(info(host), "early"));
  CHECK(until([&] { return !early.join_refusal().empty(); }));
  host.retired_cabinets(0, 55, 0b0010);
  CHECK(!host.fresh_cabinet(1));
  remaining.retired_cabinets(1, 55, 0b0010); // only the host can reopen the seat
  CHECK(!host.fresh_cabinet(1));
  host.retired_cabinets(1, 55, 0b0010);
  CHECK(host.fresh_cabinet(1));
  CHECK(until([&] { return remaining.seats()[1].state == Session::SeatView::State::open; }));

  replacement.set_diy_version(kVersion);
  CHECK(replacement.join(info(host), "new Bot", Session::JoinMode::fresh_cabinet));
  CHECK(until([&] { return host.state_wanted(); }));
  host.send_state(40, std::vector<uint8_t>(5000, 0x51));
  CHECK(until([&] { return replacement.running() && remaining.seats()[1].name == "new Bot"; }));
  CHECK_EQ(replacement.session_id(), host.session_id());
  CHECK_EQ(replacement.seats()[1].state, Session::SeatView::State::me);
  CHECK(replacement.fresh_cabinet(1));
  CHECK_EQ(host.seats()[1].diy_version, std::string(kVersion));
  CHECK_EQ(host.seats()[2].name, std::string("remaining"));
 }
 {
  // A mixed Original room keeps the protocol-16 idle takeover path.
  Session host({}, 42), removed({}, 42), legacy({}, 42), replacement({}, 42);
  host.set_diy_version(kVersion);
  removed.set_diy_version(kVersion);
  CHECK(host.host("mixed room", 3));
  CHECK(removed.join(info(host), "leaving"));
  CHECK(until([&] { return removed.greeted(); }));
  CHECK(legacy.join(info(host), "legacy"));
  CHECK(until([&] { return host.ready_players() == 3; }));
  host.start(StartInfo{});
  CHECK(until([&] { return removed.running() && legacy.running(); }));
  for (uint64_t frame = 0; frame < 20; ++frame) {
    host.local_input(frame, {});
    removed.local_input(frame, {});
    legacy.local_input(frame, {});
  }
  CHECK(until([&] { return host.inputs_known(1) == 20 && legacy.inputs_known(1) == 20; }));
  CHECK(host.remove_player(1, host.damage_players()[1].player));
  CHECK(until([&] {
      return host.seats()[1].state == Session::SeatView::State::gone &&
             legacy.seats()[1].state == Session::SeatView::State::gone;
  }));
  CHECK(!host.seats()[1].retiring);
  CHECK(!legacy.seats()[1].retiring);
  CHECK(replacement.join(info(host), "new player"));
  CHECK(until([&] { return host.state_wanted(); }));
  host.send_state(19, std::vector<uint8_t>(128, 0x51));
  CHECK(until([&] { return replacement.running() && legacy.seats()[1].name == "new player"; }));
 }
 {
  DirectRoom host(42), removed(42), remaining(42), replacement(42);
  CHECK(host.host("host", 3));
  CHECK(removed.join(host.view().host, "Bot"));
  CHECK(until([&] { return removed.view().my_seat == 1; }));
  CHECK(remaining.join(host.view().host, "remaining"));
  CHECK(until([&] { return remaining.view().my_seat == 2; }));
  const auto original_admission = host.view().seat[1].admission;
  CHECK(host.remove_player(1, original_admission));
  CHECK(until([&] { return !removed.view().ended.empty() && !remaining.view().seat[1].present; }));
  CHECK(replacement.join(host.view().host, "replacement"));
  CHECK(until([&] { return replacement.view().my_seat == 1; }));
  CHECK(!host.remove_player(1, original_admission));
  replacement.set_ready(true);
  remaining.set_ready(true);
  host.set_ready(true);
  CHECK(until([&] { return host.can_start(); }));
  CHECK(host.start());
  CHECK(until([&] { return remaining.started() && replacement.started(); }));
  CHECK(!host.remove_player(1, host.view().seat[1].admission));
 }
 return test::failures()?1:0;
}
