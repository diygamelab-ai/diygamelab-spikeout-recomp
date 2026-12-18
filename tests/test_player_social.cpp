#include "../tools/player_social.hpp"
#include "../tools/friendly_fire_history.hpp"
#include "test.hpp"
#include <cstdlib>
#include <fstream>
#include <iterator>
int main(int argc, char **argv) {
  CHECK(argc == 3);
  if (argc != 3)
    return 2;
#ifdef _WIN32
  _putenv_s("SPIKEOUT_TEST_VOICE_SERVICE_URL", argv[1]);
#else
  setenv("SPIKEOUT_TEST_VOICE_SERVICE_URL", argv[1], 1);
#endif
  auto wait = [](auto fn) {
    for (int i = 0; i < 300; ++i) {
      if (fn())
        return true;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
  };
  tools::VoiceAccount account(argv[2], "0.2.2");
  tools::PlayerSocial social(account);
  account.login("CasePlayer", "Ab12");
  CHECK(wait([&] { return !account.access_token().empty(); }));
  CHECK(social.snapshot()["profile"]["username"].as_string().empty());
  social.context(0x1234567890abcdef, 0, {});
  CHECK(wait([&] { return social.ticket() == std::string(43, 'A'); }));
  std::array<std::string, 4> tickets{
      std::string(43, 'A'), std::string(43, 'B'), {}, {}};
  social.context(0x1234567890abcdef, 0, tickets);
  CHECK(wait([&] { return social.name(1) == "AllowedFriend"; }));
  CHECK(social.name(2).empty());
  social.set_match_active(true);
  auto replacement = tickets;
  replacement[2] = std::string(43, 'C');
  social.context(0x1234567890abcdef, 0, replacement);
  std::this_thread::sleep_for(std::chrono::milliseconds(700));
  CHECK(social.name(1) == "AllowedFriend");
  CHECK(social.name(2).empty());
  CHECK(social.ticket() == tickets[0]);
  // Prepare the old roster before clearing it on leave.
  social.finish_match(0x1234567890abcdef, 0, replacement);
  social.context(0, -1, {});
  social.set_match_active(false);
  CHECK(social.name(1).empty());
  const auto proof = [] { return "sealed-room-identity"; };
  CHECK(social.snapshot()["profile"]["username"].as_string().empty());
  social.command("state");
  CHECK(wait([&] {
    return social.snapshot()["profile"]["username"].as_string() == "CasePlayer";
  }));
  const auto folder = std::filesystem::path(argv[2]).parent_path() / "friendly-fire";
  const std::string id(32, 'a');
  auto row = [&](std::string type, int frame, int hp, bool ko) {
    auto r = net::Json::object();
    r.set("account", "CasePlayer");
    r.set("room", "1234567890abcdef");
    r.set("frame", frame);
    r.set("index", 0);
    r.set("type", type);
    r.set("hp", hp);
    r.set("attackerSeat", 2);
    r.set("victimSeat", 1);
    r.set("attackerName", "GUEST, TWO");
    r.set("victimAccount", "CasePlayer");
    r.set("ko", ko);
    return r;
  };
  {
    const auto deferred = folder.parent_path() / "deferred-identity";
    {
      tools::DamageJournal journal(deferred);
      journal.append(id, row("hit", 50, 12, false), tools::DamageJournal::Destination::pending_and_csv, true);
      auto identity = row("identity", 50, 0, false);
      identity.set("victimTicket", tickets[0]);
      identity.set("attackerTicket", tickets[1]);
      journal.append(id, identity, tools::DamageJournal::Destination::pending_and_csv, true);
      CHECK(!std::filesystem::exists(deferred));
      journal.publish_match();
    }
    CHECK(tools::DamageJournal::pending(deferred, "CasePlayer", account.access_token(), [] { return false; }).empty());
    CHECK(tools::DamageJournal::pending(deferred, "AnotherAccount", account.access_token()).empty());
    auto jobs = tools::DamageJournal::pending(deferred, "CasePlayer", account.access_token());
    CHECK_EQ(jobs.size(), 1u);
    if (!jobs.empty()) {
      const auto& items = jobs.front().body["opponents"].items();
      CHECK_EQ(items.size(), 1u);
      if (!items.empty()) CHECK(items.front()["receipt"].as_string() == proof());
    }
  }
  {
    tools::DamageJournal journal(folder);
    auto first = row("hit", 100, 63, false);
    first.set("receipt", proof());
    journal.append(id, first, tools::DamageJournal::Destination::pending_and_csv, true);
    CHECK(!std::filesystem::exists(folder));
    journal.publish_match();
    journal.append(id, first); // replaying the same local row is idempotent
    journal.append(id, row("hit", 102, 12, true));
    auto delayed = row("receipt", 102, 0, false);
    delayed.set("receipt", proof());
    journal.append(id, delayed);
    journal.append(id, row("hit", 104, 99, false)); // guest, kept only locally
    auto dealt = row("hit", 107, 46, false);
    dealt.set("direction", "dealt");
    dealt.set("attackerSeat", 1);
    dealt.set("victimSeat", 2);
    dealt.set("attackerAccount", "CasePlayer");
    dealt.set("victimAccount", "AllowedFriend");
    dealt.set("receipt", proof());
    journal.append(id, dealt, tools::DamageJournal::Destination::csv);
    const std::string second_log(32, 'c');
    dealt.set("room", "0123456789abcdef");
    dealt.set("frame", 4);
    journal.append(second_log, dealt, tools::DamageJournal::Destination::csv);
    journal.append_match(second_log, 0x0123456789abcdef, {1796883600000, 0});
    journal.append_match(second_log, 0x0123456789abcdef, {1796883600000, 1796883783000});
    journal.append_match(id, 0x1234567890abcdef, {1796870000000, 1796870600000});
    CHECK(wait([&] { return std::filesystem::exists(folder / (id + ".pending.jsonl")); }));
    CHECK(tools::DamageJournal::pending(folder, "CasePlayer").empty()); // live writer
  }
  {
    std::ifstream csv(folder / (id + ".csv"));
    std::string contents((std::istreambuf_iterator<char>(csv)), std::istreambuf_iterator<char>());
    CHECK(contents.find("1234567890abcdef,107,1,2,46,0,\"CasePlayer\",\"AllowedFriend\"") != std::string::npos);
    std::ifstream pending_file(folder / (id + ".pending.jsonl"));
    contents.assign(std::istreambuf_iterator<char>(pending_file), std::istreambuf_iterator<char>());
    CHECK(contents.find("\"frame\":107") == std::string::npos);
  }
  {
    // Read 0.2.30's CSV as well as the new per-account, per-direction format.
    std::ofstream old(folder / (std::string(32, 'b') + ".csv"));
    old << "room,frame,attacker_seat,victim_seat,damage_hp,ko,attacker_account,victim_account,attacker_game_name,victim_game_name\n";
    old << "abcdef1234567890,9,1,2,22,1,\"CasePlayer\",\"\",\"YOU\",\"GUEST TWO\"\n";
  }
  const auto local = tools::FriendlyFireHistory::read(folder, "CasePlayer");
  const auto& guest = local.players.at("guest/1234567890abcdef/2P/GUEST, TWO");
  const auto& friend_row = local.players.at("account/AllowedFriend");
  CHECK(guest.name == "GUEST, TWO" && guest.totals.taken.hits == 3 && guest.totals.taken.hp == 174);
  CHECK(friend_row.registered && friend_row.totals.dealt.hits == 2 && friend_row.totals.dealt.hp == 92);
  CHECK(friend_row.matches.size() == 2);
  const auto& timing = friend_row.matches.at("0123456789abcdef").time;
  CHECK(timing.started == 1796883600000 && timing.ended == 1796883783000);
  CHECK(friend_row.matches.at("1234567890abcdef").time.started == 1796870000000);
  CHECK(local.players.at("guest/abcdef1234567890/2P/GUEST TWO").matches.at("abcdef1234567890").time.started == 0);
  CHECK(local.players.at("guest/abcdef1234567890/2P/GUEST TWO").totals.dealt.ko == 1);
  CHECK(tools::FriendlyFireHistory::read(folder, "AllowedFriend").players.empty());
  CHECK(tools::DamageJournal::pending(folder, "AnotherAccount").empty());
  {
    auto pending = tools::DamageJournal::pending(folder, "CasePlayer");
    CHECK(pending.size() == 1);
    if (pending.size() != 1) return 2;
    CHECK(pending[0].body["opponents"].items().size() == 1);
    CHECK(pending[0].body["opponents"].items()[0]["hp"].as_number() == 75);
    CHECK(!tools::DamageJournal::sync(pending[0], account.access_token()).empty());
    CHECK(std::filesystem::exists(pending[0].path));
    CHECK(!tools::DamageJournal::sync(pending[0], account.access_token()).empty());
    CHECK(std::filesystem::exists(pending[0].path));
    CHECK(!tools::DamageJournal::sync(pending[0], account.access_token()).empty()); // older server omitted the timing acknowledgment
    CHECK(std::filesystem::exists(pending[0].path));
  } // Skip: pending lock released, file stays for the next launch.
  {
    auto pending = tools::DamageJournal::pending(folder, "CasePlayer");
    CHECK(pending.size() == 1);
    if (pending.size() != 1) return 2;
    CHECK(tools::DamageJournal::sync(pending[0], account.access_token()).empty());
    CHECK(std::filesystem::exists(folder / (id + ".acked.json")));
    CHECK(std::filesystem::exists(folder / (id + ".pending.jsonl")));
  }
  CHECK(tools::DamageJournal::pending(folder,"CasePlayer").empty());
  { // A later proof sends ONLY the previously unresolved hit, under a new immutable batch ID.
    tools::DamageJournal journal(folder);
    auto delayed=row("receipt",104,0,false); delayed.set("receipt",proof()); journal.append(id,delayed);
  }
  {
    auto pending=tools::DamageJournal::pending(folder,"CasePlayer"); CHECK(pending.size()==1);
    if(pending.size()!=1) return 2;
    CHECK(pending[0].body["opponents"].items()[0]["hp"].as_number()==99);
    CHECK(tools::DamageJournal::sync(pending[0],account.access_token()).empty());
  }
  CHECK(tools::DamageJournal::pending(folder,"CasePlayer").empty());
  CHECK(std::filesystem::exists(folder/(id+".synced.jsonl")));
  CHECK(!tools::DamageJournal::has_records(folder));
  {
    auto legacy=row("hit",999,30,false); legacy.set("receipt",proof());
    const auto legacy_path=folder/(std::string(32,'e')+".pending.jsonl");
    { std::ofstream out(legacy_path); out<<legacy.dump()<<'\n'; }
    CHECK(tools::DamageJournal::pending(folder,"CasePlayer").empty());
    CHECK(std::filesystem::exists(legacy_path)); // never assign an ambiguous old upload a fresh ID
  }

  social.context(0x1111111111111111, 0, {});
  CHECK(social.name(1).empty());
  account.clear();
  CHECK(wait([&] { return account.access_token().empty(); }));
  CHECK(wait([&] {
    return social.ticket().empty() &&
           social.snapshot()["profile"]["username"].as_string().empty();
  }));
  return test::failures() ? 1 : 0;
}
