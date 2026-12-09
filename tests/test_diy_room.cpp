#include "test.hpp"
#include "net/direct.hpp"
#include "net/session.hpp"
#include <chrono>
#include <thread>
using namespace net;
using namespace std::chrono_literals;
template<class F> bool until(F f) {const auto end=std::chrono::steady_clock::now()+5s;do{if(f())return true;std::this_thread::sleep_for(10ms);}while(std::chrono::steady_clock::now()<end);return false;}
GameInfo info(Session& host){GameInfo g;g.session=host.session_id();g.build=42;g.name="host";g.seats=3;g.taken=1;g.host={0x7f000001u,host.port()};return g;}
int main(){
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
 return test::failures()?1:0;
}
