#include "test.hpp"
#include "training_fixture.hpp"
#define SPIKEOUT_NO_SDL
#include "../tools/network_training.hpp"
#include "../tools/problem_report.hpp"
#include <filesystem>
#include <thread>

namespace {
struct Sandbox {
    std::filesystem::path path;
    Sandbox() {
        std::array<uint8_t, 8> random{};
        net::random_bytes(random.data(), random.size());
        path = std::filesystem::temp_directory_path() / ("spikeout-training-" + tools::lock::hex(random.data(), random.size()));
        std::filesystem::create_directories(path);
    }
    ~Sandbox() { std::error_code error; std::filesystem::remove_all(path, error); }
};
}
TEST_CASE("network copies choose senders without changing the recorder") {
    tools::training::NetworkSource s;
    s.selected = true; s.seat = 1; s.host = 0;
    CHECK(!s.may_send());
    s.source = tools::training::HostSource::diy;
    CHECK(!s.may_send());
    s.seat = 0; CHECK(s.may_send());
    s.source = tools::training::HostSource::original; s.seat = 2; CHECK(s.may_send());
    s.migration = true; CHECK(!s.may_send());
    s.migration = false; s.selected = false; CHECK(!s.may_send());
}
TEST_CASE("network delivery copy survives original pruning and trims only the copy") {
    Sandbox box;
    const auto source = box.path / "net-game-fixture.inputs";
    tools::net_record::Writer writer;
    CHECK(writer.start(source.string(), 2, 120));
    writer.frame(std::vector<tools::net_record::Inputs>(2));
    writer.close();
    const auto original = tools::report::detail::read_all(source);
    { std::ofstream out(source, std::ios::binary | std::ios::app); out.put('x'); }
    const auto packed = net::compress(training_fixture_linked(120,2));
    const auto state = box.path / "net-game-fixture.state";
    CHECK(tools::training::copy_write(state, std::string(packed.begin(), packed.end())));
    CHECK(tools::training::copy_write(box.path / "net-game-fixture.events", "network timeline"));
    tools::training::NetworkSource info;
    info.selected = true; info.source = tools::training::HostSource::original;
    info.room = "0123456789abcdef"; info.name = "Player2"; info.seat = 1;
    const auto copy = box.path / "delivery";
    CHECK(tools::training::NetworkCopies::snapshot(source, copy, info));
    CHECK_EQ(tools::report::detail::read_all(tools::training::copy_generation(copy) / "replay.inputs"), original);
    CHECK_EQ(tools::report::detail::read_all(source), original + "x");
    CHECK_EQ(tools::report::detail::read_all(tools::training::copy_generation(copy) / "replay.events"), std::string("network timeline"));
    tools::net_record::prune(box.path.string(), 0);
    CHECK(!std::filesystem::exists(source));
    CHECK(std::filesystem::exists(tools::training::copy_generation(copy) / "replay.inputs"));
    CHECK(std::filesystem::exists(tools::training::copy_generation(copy) / "replay.state"));
}
TEST_CASE("incomplete original state never replaces a valid delivery copy") {
    Sandbox box;
    const auto source = box.path / "net-game-fixture.inputs";
    tools::net_record::Writer writer;
    CHECK(writer.start(source.string(), 1, 1)); writer.frame({{}}); writer.close();
    const auto packed = net::compress(training_fixture_linked(1,1));
    const auto state = box.path / "net-game-fixture.state";
    CHECK(tools::training::copy_write(state, std::string(packed.begin(), packed.end())));
    const auto copy = box.path / "delivery";
    tools::training::NetworkSource info;
    CHECK(tools::training::NetworkCopies::snapshot(source, copy, info));
    const auto good = tools::report::detail::read_all(tools::training::copy_generation(copy) / "replay.state");
    CHECK(tools::training::copy_write(state, good.substr(0, good.size() / 2)));
    CHECK(!tools::training::NetworkCopies::snapshot(source, copy, info));
    CHECK_EQ(tools::report::detail::read_all(tools::training::copy_generation(copy) / "replay.state"), good);
}
TEST_CASE("original problem saver actually writes a locked communication error bundle") {
    Sandbox box;
    CHECK(tools::lock::owner_key().has_value());
    {
        tools::problems::Saver saver;
        saver.start(box.path.string() + "/", "restoration test", [] { return std::string("counts"); });
        saver.note("comm-error", "synthetic diagnostic only", 120);
        // Destruction joins the worker and drains its queued original-format problem bundles.
    }
    bool found = false;
    if (std::filesystem::exists(box.path / "saves"))
        for (const auto& entry : std::filesystem::directory_iterator(box.path / "saves")) {
            const auto name = entry.path().filename().string();
            if (name.ends_with("-comm-error.zip.locked")) {
                const auto bytes = tools::report::detail::read_all(entry.path());
                found = tools::lock::is_locked({bytes.begin(), bytes.end()});
            }
        }
    CHECK(found);
}
TEST_CASE("delivery observer copies later events and holds a room after host migration") {
    Sandbox box;
    const auto inputs = box.path / "net-game-fixture.inputs";
    tools::net_record::Writer writer;
    CHECK(writer.start(inputs.string(), 1, 1)); writer.frame({{}}); writer.close();
    const auto packed = net::compress(training_fixture_linked(1,1));
    CHECK(tools::training::copy_write(box.path / "net-game-fixture.state", {packed.begin(), packed.end()}));
    CHECK(tools::training::copy_write(box.path / "net-game-fixture.events", "first"));
    const auto root = box.path / "copies";
    tools::training::NetworkSource info;
    info.selected = true; info.source = tools::training::HostSource::original;
    info.room = "abc"; info.host_name = "old host";
    tools::training::NetworkCopies observer(root);
    observer.observe(inputs, info);
    const auto wait_for = [&](const auto& predicate) {
        for (int i = 0; i < 60; ++i) {
            if (std::filesystem::exists(root))
                for (const auto& entry : std::filesystem::directory_iterator(root))
                    if (predicate(entry.path())) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return false;
    };
    CHECK(wait_for([](const auto& dir) { return std::filesystem::exists(tools::training::copy_generation(dir) / "range.json"); }));
    CHECK(tools::training::copy_write(box.path / "net-game-fixture.events", "first then later error"));
    CHECK(wait_for([](const auto& dir) { return tools::report::detail::read_all(tools::training::copy_generation(dir) / "replay.events") == "first then later error"; }));
    info.host = 1; info.host_name = "new host";
    observer.observe(inputs, info);
    CHECK(wait_for([](const auto& dir) {
        const auto source = net::Json::parse(tools::report::detail::read_all(dir / "source.json"));
        return source && (*source)["migration"].as_bool() && !(*source)["eligible"].as_bool();
    }));
}

TEST_CASE("failed generation commit retains every file in the previous generation") {
    Sandbox box; const auto inputs=box.path/"game.inputs", dir=box.path/"copy";
    tools::net_record::Writer writer;
    CHECK(writer.start(inputs.string(),1,1)); writer.frame({{}}); writer.close();
    const auto state=net::compress(training_fixture_linked(1,1));
    CHECK(tools::training::copy_write(box.path/"game.state",{state.begin(),state.end()}));
    tools::training::NetworkSource source; source.selected=true;
    CHECK(tools::training::NetworkCopies::snapshot(inputs,dir,source));
    const auto previous=tools::training::copy_generation(dir);
    CHECK(tools::training::valid_copy(previous));
    CHECK(!tools::training::NetworkCopies::snapshot(inputs,dir,source,true,[](auto&){return false;}));
    CHECK_EQ(tools::training::copy_generation(dir),previous);
    CHECK(tools::training::valid_copy(previous));
    CHECK(tools::training::copy_write(previous/"replay.inputs","damaged"));
    CHECK(!tools::training::valid_copy(previous));
}
TEST_CASE("known DIY guests do not create delivery copies") {
    Sandbox box; tools::training::NetworkCopies copies(box.path/"copies");
    tools::training::NetworkSource source; source.selected=true; source.source=tools::training::HostSource::diy;
    source.seat=1; source.host=0; copies.observe(box.path/"not-needed.inputs",source);
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    CHECK(!std::filesystem::exists(box.path/"copies"));
}

TEST_CASE("Train Bots Off freezes committed bytes and still tracks host changes") {
    Sandbox box; const auto inputs=box.path/"game.inputs",root=box.path/"copies";
    tools::net_record::Writer writer; CHECK(writer.start(inputs.string(),1,1)); writer.frame({{}}); writer.close();
    const auto state=net::compress(training_fixture_linked(1,1));
    CHECK(tools::training::copy_write(box.path/"game.state",{state.begin(),state.end()}));
    tools::training::NetworkCopies copies(root); tools::training::NetworkSource source;
    source.selected=true; source.source=tools::training::HostSource::original; source.host_name="host";
    copies.observe(inputs,source);
    std::filesystem::path dir;
    for(int i=0;i<60 && dir.empty();++i) {
        if(std::filesystem::exists(root)) for(const auto& entry:std::filesystem::directory_iterator(root))
            if(std::filesystem::exists(entry.path()/"current")) dir=entry.path();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    CHECK(!dir.empty()); if(dir.empty()) return;
    copies.set_enabled(false); const auto before=tools::report::detail::read_all(dir/"current");
    CHECK(tools::training::copy_write(box.path/"game.events","later event"));
    source.selected=false; source.host=1; source.host_name="new host"; copies.observe(inputs,source);
    std::this_thread::sleep_for(std::chrono::milliseconds(1300));
    CHECK_EQ(tools::report::detail::read_all(dir/"current"),before);
    const auto policy=net::Json::parse(tools::report::detail::read_all(dir/"source.json"));
    CHECK(policy && (*policy)["migration"].as_bool());
}

TEST_CASE("pointer rename followed by a failed flush retains its generation") {
    Sandbox box; const auto inputs=box.path/"game.inputs",dir=box.path/"copy";
    tools::net_record::Writer writer; CHECK(writer.start(inputs.string(),1,1)); writer.frame({{}}); writer.close();
    const auto state=net::compress(training_fixture_linked(1,1));
    CHECK(tools::training::copy_write(box.path/"game.state",{state.begin(),state.end()}));
    tools::training::NetworkSource source; source.selected=true;
    CHECK(!tools::training::NetworkCopies::snapshot(inputs,dir,source,false,[&](const auto& name){
        CHECK(tools::training::copy_write(dir/"current",name)); return false;
    }));
    CHECK(tools::training::valid_copy(tools::training::copy_generation(dir)));
}

TEST_CASE("shorter or mismatched input sources cannot replace a committed range") {
    Sandbox box; const auto inputs=box.path/"game.inputs",dir=box.path/"copy";
    tools::net_record::Writer writer; CHECK(writer.start(inputs.string(),1,1)); writer.frame({{}}); writer.frame({{}}); writer.close();
    const auto state=net::compress(training_fixture_linked(1,1));
    CHECK(tools::training::copy_write(box.path/"game.state",{state.begin(),state.end()}));
    tools::training::NetworkSource source; source.selected=true;
    CHECK(tools::training::NetworkCopies::snapshot(inputs,dir,source));
    const auto previous=tools::training::copy_generation(dir);
    auto bytes=tools::report::detail::read_all(inputs); bytes.resize(bytes.size()-4);
    CHECK(tools::training::copy_write(inputs,bytes));
    CHECK(!tools::training::NetworkCopies::snapshot(inputs,dir,source,true));
    CHECK_EQ(tools::training::copy_generation(dir),previous);
    CHECK(tools::training::valid_copy(previous));
}

TEST_CASE("host changes before Train Bots is first enabled are remembered without writing copies") {
    Sandbox box; const auto inputs=box.path/"game.inputs",root=box.path/"copies";
    tools::net_record::Writer writer; CHECK(writer.start(inputs.string(),1,1)); writer.frame({{}}); writer.close();
    const auto packed=net::compress(training_fixture_linked(1,1));
    CHECK(tools::training::copy_write(box.path/"game.state",{packed.begin(),packed.end()}));
    tools::training::NetworkCopies copies(root); tools::training::NetworkSource source;
    source.source=tools::training::HostSource::original; source.host_name="first"; source.selected=false;
    copies.observe(inputs,source); source.host=1; source.host_name="second"; copies.observe(inputs,source);
    CHECK(!std::filesystem::exists(root));
    source.selected=true; copies.observe(inputs,source);
    bool held=false;
    for(int i=0;i<50 && !held;++i) {
        if(std::filesystem::exists(root)) for(const auto& entry:std::filesystem::directory_iterator(root)) {
            const auto policy=net::Json::parse(tools::report::detail::read_all(entry.path()/"source.json"));
            held=policy && (*policy)["migration"].as_bool() && !(*policy)["eligible"].as_bool() &&
                std::filesystem::exists(entry.path()/"current");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    CHECK(held);
}
