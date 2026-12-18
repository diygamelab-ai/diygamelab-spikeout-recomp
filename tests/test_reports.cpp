// What the problem reports keep: how many bundles a run (tools/problem_limits.hpp), and a network game's history
// (tools/game_history.hpp).
#include "test.hpp"
#include "training_fixture.hpp"

#include "../tools/game_history.hpp"
#include "../tools/problem_limits.hpp"
#define SPIKEOUT_NO_SDL
#include "../tools/player_report.hpp"
#include "../tools/support_report.hpp"

#include <filesystem>
#include <fstream>

#include <string>

using namespace tools;
using history::History;
using history::Sample;

TEST_CASE("DIY streaming encryption interoperates with original SPKLOCK1 including partial blocks") {
    namespace fs=std::filesystem;const auto dir=fs::temp_directory_path()/support_report::new_id();fs::create_directories(dir);
    const auto pair=lock::make_pair();CHECK(pair);if(!pair)return;
    const auto secret=lock::key_from_hex(pair->first),owner=lock::key_from_hex(pair->second);CHECK(secret&&owner);if(!secret||!owner)return;
    for(const size_t count:{size_t{0},size_t{1},size_t{63},size_t{64},size_t{65},size_t{65535},size_t{65536},size_t{65537},size_t{131109}}) {
        std::string bytes(count,'x');for(size_t i=0;i<count;++i)bytes[i]=char(i*37);
        CHECK(delivery::copy_write(dir/"plain",bytes));
        diy_report_stream::crypt_file(dir/"plain",dir/"locked",*owner,count);
        const auto encoded=delivery::read_all(dir/"locked");
        const auto opened=lock::open(std::vector<uint8_t>(encoded.begin(),encoded.end()),*secret);
        CHECK(opened&&std::string(opened->begin(),opened->end())==bytes);
        const auto old=lock::seal(std::vector<uint8_t>(bytes.begin(),bytes.end()),*owner);
        CHECK(delivery::copy_write(dir/"old",std::string(old.begin(),old.end())));
        CHECK(diy_report_stream::unlock_file(dir/"old",dir/"opened",*secret));CHECK(delivery::read_all(dir/"opened")==bytes);
        auto bad=encoded;bad[64]^=1;CHECK(delivery::copy_write(dir/"bad",bad));
        CHECK(!diy_report_stream::unlock_file(dir/"bad",dir/"invalid",*secret));CHECK(!fs::exists(dir/"invalid"));
        auto wrong=*secret;wrong[17]^=1;
        CHECK(!diy_report_stream::unlock_file(dir/"locked",dir/"wrong-key",wrong));CHECK(!fs::exists(dir/"wrong-key"));
        if(count){bad=encoded;bad[lock::kHead]^=1;CHECK(delivery::copy_write(dir/"bad-body",bad));
            CHECK(!diy_report_stream::unlock_file(dir/"bad-body",dir/"invalid-body",*secret));CHECK(!fs::exists(dir/"invalid-body"));}
    }
    std::error_code error;fs::remove_all(dir,error);
}

TEST_CASE("DIY streaming input length agrees with original complete frame calculation") {
    namespace fs=std::filesystem;const auto dir=fs::temp_directory_path()/support_report::new_id();fs::create_directories(dir);
    for(uint64_t first:{0u,1u,3u,119u,120u,121u})for(size_t count:{1u,119u,120u,121u,240u}){
        net_record::Writer writer;CHECK(writer.start((dir/"inputs").string(),4,first));
        for(size_t i=0;i<count;++i)writer.frame(std::vector<net_record::Inputs>(4));writer.close();
        auto data=delivery::read_all(dir/"inputs");
        for(size_t cut=0;cut<48&&cut<data.size()-24;++cut){const auto size=data.size()-cut;CHECK(delivery::copy_write(dir/"cut",data.substr(0,size)));
            uint64_t a=0,b=0;const auto original=net_record::complete_size(std::string_view(data).substr(0,size),&a,&b);
            const auto stream=diy_report_stream::input_range(dir/"cut");CHECK_EQ(stream.bytes,original);if(original){CHECK_EQ(stream.first,a);CHECK_EQ(stream.last,b);}}
    }
    std::error_code error;fs::remove_all(dir,error);
}

TEST_CASE("Communication error snapshot is selected only for a unique same-room native save") {
    const std::string detail = "the game's Communication error on the screen at frame 720: QA";
    const std::string game = "0123456789abcdef/1/1";
    const std::string seen = "[  13.000] spikeout: " + detail + " [room/round/seat " + game + "]\n";
    const std::string saved = "[  13.200] problem: problem-20261218-130001-comm-error saved (" +
                              detail + "; 100 KB, locked: Report a problem takes it in)\n";
    const std::string after = "[  30.000] problem: problem-20261218-130020-comm-error-after saved (" + detail + "; ignored)\n";
    auto select = [&](const std::string& text) {
        std::istringstream log(text);
        return report::communication_snapshot_name(log, game, detail, {});
    };
    CHECK_EQ(select(seen + saved + after), std::string("problem-20261218-130001-comm-error.zip.locked"));
    CHECK(select(seen + after).empty());
    CHECK(select(saved + seen).empty());
    CHECK(select(seen + saved + saved).empty());
    CHECK(select(seen + saved + "problem: problem-20261218-130001-comm-error saved (other error; 100 KB)\n").empty());
    CHECK(select(seen + saved + "spikeout: " + detail + " [room/round/seat ffffffffffffffff/1/1]\n").empty());
    CHECK(select(seen + "problem: problem-20261218-130001-comm-error saved (" +
                 detail + " (no boards' state: a save under way); 100 KB)\n").empty());
}

TEST_CASE("automatic_report_without_replay_cannot_become_a_successful_logs_only_delivery") {
    namespace fs=std::filesystem;
    const auto folder=fs::temp_directory_path()/support_report::new_id();
    fs::create_directories(folder);
    const auto match=support_report::new_id();
    support_report::Delivery candidate; candidate.automatic=candidate.final=true; candidate.recording="logs";
    support_report::Sender sender;
    sender.send(folder.string()+"/",match,std::nullopt,candidate,std::nullopt,"QA","no replay","0.2.105");
    sender.wait_until_prepared();
    for(int n=0;n<1000 && sender.status->busy;++n) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    CHECK(!sender.status->busy);
    CHECK(!fs::exists(support_report::case_path(folder.string()+"/",match)/"pending"));
    CHECK(!fs::exists(support_report::case_path(folder.string()+"/",match)/"received"));
    CHECK(!sender.take_automatic_confirmation());
    std::error_code error;fs::remove_all(folder,error);
}

static void make_report_fixture(const char* output,const char* source,uint64_t event_bytes,uint64_t input_bytes) {
    namespace fs=std::filesystem;
    const fs::path root(output);
    fs::create_directories(root);
    const std::string name="net-game-20261217-235516-461-host";
    for(const auto* extension:{".state",".inputs"})
        fs::copy_file(fs::path(source)/(name+extension),root/(name+extension),fs::copy_options::overwrite_existing);
    // Expand only this disposable timeline copy, never a player's/original writer's files.
    const auto source_events=report::detail::read_all(fs::path(source)/(name+".events"));
    std::ofstream events(root/(name+".events"),std::ios::binary|std::ios::trunc);events<<source_events;
    uint64_t remaining=event_bytes;
    std::array<char,64*1024> extra{};extra.fill('Q');
    while(remaining){const auto n=std::min<uint64_t>(remaining,extra.size());events.write(extra.data(),static_cast<std::streamsize>(n));remaining-=n;}events.close();CHECK(bool(events));
    if(input_bytes){
        std::ofstream inputs(root/(name+".inputs"),std::ios::binary|std::ios::app);remaining=input_bytes;extra.fill(0);
        while(remaining){const auto n=std::min<uint64_t>(remaining,extra.size());inputs.write(extra.data(),static_cast<std::streamsize>(n));remaining-=n;}inputs.close();CHECK(bool(inputs));
        fs::resize_file(root/(name+".inputs"),diy_report_stream::input_range(root/(name+".inputs")).bytes);}
    report::ReportReplay replay; replay.inputs=root/(name+".inputs");
    const auto key=lock::key_from_hex("d9fd33824dd89b0af6c56e51ab51e0386a2a13414435cb183a231ad6faff384b");
    const auto saved=report::make_stream_report(root.string()+"/","0.2.107 local QA",
        "Communication error transport QA; expanded disposable timeline, not a natural failure",
        &replay,key,{},root/"report.zip",true,true);
    CHECK(saved.attached); CHECK(fs::file_size(saved.zip)>32u*1024*1024);
    support_report::Delivery pending;
    pending.request="10510510510510510510510510510510";
    pending.recording=name; pending.first=saved.first; pending.last=saved.last;
    pending.final=pending.automatic=true; pending.version="0.2.107"; pending.game="16b4b0fbbc19b5bd/1/1";
    CHECK(support_report::write(root/"pending",pending.encode()));
}
TEST_CASE("report_large_encrypted_fixture_uses_existing_diy_key") {
    const char* source=std::getenv("SUPPORT_TEST_REPORT_SOURCE");if(!source||test::failures())return;
    if(const char* batch=std::getenv("SUPPORT_TEST_STREAM_BATCH")) {
        const auto root=std::filesystem::path(batch);constexpr uint64_t gib=1024ull*1024*1024;
        for(int i=0;i<3;++i){const auto path=root/(i==0?"over-1GiB":i==1?"over-4GiB":"multi-over-4GiB");
            std::printf("Preparing full ZIP64 fixture %s\n",path.string().c_str());std::fflush(stdout);
            make_report_fixture(path.string().c_str(),source,(i==0?gib:i==1?4*gib:2*gib)+65537,i==2?2*gib+65537:0);
            std::printf("Prepared full ZIP64 fixture %s\n",path.string().c_str());std::fflush(stdout);}
    } else if(const char* output=std::getenv("SUPPORT_TEST_REPORT_FIXTURE")) {
        const char* size=std::getenv("SUPPORT_TEST_REPORT_BYTES");const char* inputs=std::getenv("SUPPORT_TEST_INPUT_BYTES");
        make_report_fixture(output,source,size?std::strtoull(size,nullptr,10):40u*1024*1024,inputs?std::strtoull(inputs,nullptr,10):0);
    }
}

using std::chrono::seconds;

TEST_CASE("reports_places_kept_for_the_problems_that_say_most") {
    problems::Limits l;
    auto now = std::chrono::steady_clock::now();
    auto take = [&](const char* kind) {
        now += seconds(61);
        return l.take(kind, now);
    };
    // (packet checks and slow minutes, an hour of them: two each)
    int kept = 0;
    for (int i = 0; i < 20; ++i) kept += take("node") + take("slow") + take("stall") + take("join") + take("capture");
    CHECK_EQ(kept, problems::kMaxOrdinary);
    CHECK_EQ(l.dropped().at("node"), 18);
    // (and these still kept after them)
    CHECK(take("watching"));
    CHECK(take("watching-stuck"));
    CHECK(take("hang"));
    CHECK(take("desync"));
    // (one kind not twice within a minute)
    CHECK(!l.take("desync", now + seconds(5)));
    for (int i = 0; i < 20; ++i) kept += take("hang") + take("desync") + take("crash") + take("comm-error");
    CHECK_EQ(kept + 4, problems::kMaxRun);
}

TEST_CASE("reports_a_long_games_bundle_fits")
{
    std::string events = "# first\n";
    while (events.size() < 20000) events += "an event\n";
    events += "# last\n";
    std::vector<std::pair<std::string, std::string>> files{{"a.state", std::string(5000, 'x')}, {"a.events", events}};
    problems::fit(files, 30000, 500, 2000); // (fits: as it is)
    CHECK_EQ(files[1].second.size(), events.size());
    problems::fit(files, 12000, 500, 2000);
    CHECK(files[0].second.size() + files[1].second.size() < 12000);
    CHECK(files[1].second.size() > 5500);
    CHECK_EQ(files[1].second.rfind("# first\n", 0), std::size_t{0});
    CHECK(files[1].second.ends_with("# last\n"));
    CHECK_EQ(files[0].second.size(), std::size_t{5000});
}

TEST_CASE("reports_who_is_slow") {
    CHECK_EQ(history::why_slow(1.0, 9, 1, 100), std::string("full speed"));
    CHECK_EQ(history::why_slow(0.57, 30, -1, 0), std::string("this PC is too slow"));
    CHECK_EQ(history::why_slow(0.57, 9, 1, 80), std::string("waiting for seat 2")); // (a fast PC held by another)
    CHECK_EQ(history::why_slow(0.57, 9, 1, 10), std::string("not this PC's work, the cause not known"));
}

TEST_CASE("reports_history_of_a_game_slow_then_watching") {
    History h;
    auto t = std::chrono::steady_clock::now();
    Sample s;
    h.game_began("abc", s, t);
    bool went = false, stuck = false;
    int went_at = 0, stuck_at = 0;
    for (int i = 1; i <= 200; ++i) {
        t += seconds(1);
        s.frame += i < 60 ? 57 : 33; // (slow from a minute on)
        s.behind_seat = i >= 60 ? 1 : -1;
        s.got += 40 << 10;
        s.watching = i >= 100 && i < 120; // (its watching stops being said while its boards come again: still away)
        s.catching_up = i >= 100 && i < 150;
        if (i == 50) s.one_board = true;
        const auto f = h.sample(s, t);
        if (f.went_watching) {
            CHECK(!went);
            went = true, went_at = i;
        }
        if (f.stuck_watching) {
            CHECK(!stuck);
            stuck = true, stuck_at = i;
        }
    }
    CHECK_EQ(went_at, 100);
    CHECK_EQ(stuck_at, 130);
    const std::string text = h.text();
    CHECK(text.find("one board from here") != std::string::npos);
    CHECK(text.find("playing again after watching 50 s") != std::string::npos);
    CHECK(text.find("got 40 KB/s") != std::string::npos);
    CHECK(text.find("seat 2 behind 100%") != std::string::npos);
    CHECK_EQ(h.lately(3).rfind("waiting for seat 2", 0), std::size_t{0});
    h.game_ended("left", t);
    const std::string j = h.summary_json();
    CHECK(j.find("\"ended\":\"left\",\"watching\":{\"times\":1,\"seconds\":50,\"longest\":50,\"at_end\":false}") != std::string::npos);
    CHECK(j.find("\"waiting for seat 2\":90") != std::string::npos);
    // (the next game in the same room says this one)
    h.game_began("abc", s, t + seconds(5));
    CHECK(h.summary_json().find("\"same_room\":true,\"room\":\"abc\",\"ended\":\"left\",\"seconds\":200") != std::string::npos);
}

TEST_CASE("reports_history_of_a_long_game_fits") {
    History h;
    auto t = std::chrono::steady_clock::now();
    Sample s;
    h.game_began("abc", s, t);
    for (int i = 1; i <= 3 * 3600; ++i) {
        t += seconds(1);
        s.frame += 57, s.sent += 50000, s.ping = {120, 85, 240, 99};
        h.sample(s, t);
        if (i % 20 == 0) h.event("seat 3's cabinet state loaded (its backup), waited 250 ms for", t);
    }
    h.event("the last \"thing\"", t);
    const std::string j = h.json("\"version\":\"x\"");
    CHECK(j.size() <= history::kMostText);
    CHECK(j.size() > history::kMostText / 3);
    CHECK(j.find("the last \\\"thing\\\"") != std::string::npos);
    CHECK_EQ(j.substr(j.size() - 2), std::string("]}"));
}

TEST_CASE("reports_the_last_game_kept") {
    const history::Last l{"abc", "", 1000, 200, true};
    const auto back = history::last_from(history::last_text(l));
    CHECK(back.has_value());
    CHECK_EQ(back->room, l.room);
    CHECK_EQ(back->seconds, l.seconds);
    CHECK(back->watching && back->ended.empty());
    CHECK(!history::last_from("nothing").has_value());
}

TEST_CASE("manual_report_selects_and_encrypts_a_complete_replay") {
    namespace fs = std::filesystem;
    const auto folder = fs::temp_directory_path() /
        ("spikeout-manual-report-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); }
    } cleanup{folder};
    fs::create_directories(folder / "saves");
    fs::create_directories(folder / "test-course-saves");

    const auto inputs = folder / "test-course-saves/net-game-20261215-120000-123-host.inputs";
    const auto state = inputs.parent_path() / "net-game-20261215-120000-123-host.state";
    {
        net_record::Writer writer;
        CHECK(writer.start(inputs.string(), 2, 1));
        writer.frame({{}, {}});
    }
    { std::ofstream out(inputs, std::ios::binary | std::ios::app); out << "xy"; }
    { const auto packed=net::compress(training_fixture_linked(1,2)); std::ofstream out(state,std::ios::binary); out.write(reinterpret_cast<const char*>(packed.data()),packed.size()); }
    const auto replays = report::report_replays(folder.string() + "/");
    CHECK_EQ(replays.size(), std::size_t{1});
    CHECK(replays[0].christmas);
    CHECK(replays[0].label().find("Christmas Course") != std::string::npos);
    CHECK_EQ(net_record::complete_size(report::detail::read_all(inputs)), std::size_t{32});

    const auto pair = lock::make_pair();
    CHECK(pair.has_value());
    if (!pair) return;
    const auto public_key = lock::key_from_hex(pair->second);
    CHECK(public_key.has_value());
    if (!public_key) return;
    const auto saved = report::make_report(folder.string() + "/", "test system", "test note",
                                           &replays[0], public_key);
    CHECK(!saved.zip.empty());
    CHECK(saved.replay_status.find(replays[0].label())==0);
    CHECK(saved.replay_status.find("Available replay frames 1-1")!=std::string::npos);
    const auto zip = report::detail::read_all(saved.zip);
    CHECK(zip.find(".inputs.locked") != std::string::npos);
    CHECK(zip.find(".state.locked") != std::string::npos);
    CHECK(zip.find("SPKLOCK1") != std::string::npos);
    CHECK(zip.find("state-secret") == std::string::npos);
    CHECK(zip.find("replay.txt") != std::string::npos);
}
