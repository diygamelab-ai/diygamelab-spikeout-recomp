#include "training_fixture.hpp"
#define SPIKEOUT_NO_SDL
#include "../tools/training_replay.hpp"
#include "../tools/support_report.hpp"
#include <chrono>
#include <thread>

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    namespace fs = std::filesystem;
    using namespace tools;
    const fs::path root(argv[1]);
    const std::string phase(argv[2]);
    const bool solo=phase.starts_with("solo-");
    const std::string id=solo ? "solo-0123456789abcdef0123456789abcdef" : "net-0123456789abcdef-123";
    auto key = lock::owner_key();
    if (!key) return 3;
    if (phase=="nokey" || phase=="solo-durable") key.reset();
    std::optional<tools::InstanceLock> other_launch;
    if (phase=="locked" || phase=="active") {
        std::error_code error;
        other_launch.emplace(phase=="active" ? root/"network-copies"/id/"active.lock" : root/"network-upload.lock",error);
        if (error) return 9;
    }
    if (phase=="support-auto-missing") {
        support_report::Sender sender; support_report::Delivery delivery;
        delivery.automatic=true; delivery.final=true; delivery.recording="missing-replay";
        sender.send(root.string()+"/",std::string(32,'a'),{},delivery,key,"local fixture","comm error",net::kVersion);
        for(int i=0;i<100;++i) {
            if (!sender.status->busy) {
                const auto dir=support_report::case_path(root.string()+"/",std::string(32,'a'));
                return !fs::exists(dir/"pending") && !fs::exists(dir/"received") &&
                    !sender.take_automatic_confirmation() && sender.status->text.find("Could not prepare")!=std::string::npos ? 0 : 14;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return 15;
    }
    if (phase.starts_with("support-")) {
        const auto dir=support_report::case_path(root.string()+"/",std::string(32,'a'));
        const bool logs=phase=="support-manual-logs";
        const bool retry=phase=="support-resume";
        const bool fails=phase=="support-interrupt" || phase=="support-reject";
        support_report::Delivery delivery;
        std::optional<report::ReportReplay> replay;
        if (!retry) {
            delivery.automatic=!logs; delivery.final=true; delivery.recording=logs ? "logs" : "net-game-support";
            if (!logs) {
                fs::create_directories(root);
                const auto inputs=root/"net-game-support.inputs";
                net_record::Writer writer;
                if (!writer.start(inputs.string(),2,120)) return 20;
                writer.frame(std::vector<net_record::Inputs>(2)); writer.close();
                const auto packed=net::compress(training_fixture_linked(120,2));
                if (!training::copy_write(root/"net-game-support.state",{packed.begin(),packed.end()}) ||
                    !training::copy_write(root/"net-game-support.events",std::string(9u*1024*1024,'R'))) return 21;
                replay.emplace(); replay->inputs=inputs;
            }
        }
        const auto was=retry ? support_report::read(dir/"pending") : support_report::Delivery{};
        if (retry && was.request.empty()) return 22;
        support_report::Sender sender;
        sender.send(root.string()+"/",std::string(32,'a'),replay,delivery,key,"local fixture","v2 report QA",net::kVersion);
        sender.wait_until_prepared();
        for (int i=0;i<300 && sender.status->busy;++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (sender.status->busy) return 23;
        if (fails) return fs::exists(dir/"pending") && fs::exists(dir/"report.zip") &&
            !fs::exists(dir/"received") && !sender.take_automatic_confirmation() ? 0 : 24;
        const auto received=support_report::read(dir/"received");
        if (received.number!=23 || received.digest.size()!=128 || !received.size ||
            fs::exists(dir/"pending") || fs::exists(dir/"report.zip")) return 25;
        if (retry && (received.request!=was.request || received.digest!=was.digest || received.size!=was.size)) return 26;
        if (sender.take_automatic_confirmation()==logs) return 27;
        return 0;
    }
    if (phase=="solo-packfail") fs::create_directories(root/(id+".tmp"));
    training::Queue queue(root,key,true,[]{return std::string{};}, true, {}, phase=="solo-deferred");
    const auto copy = root / "network-copies" / id;
    if (phase=="solo-durable" || phase=="solo-live" || phase=="solo-packfail" || phase=="solo-large-reject" || phase=="solo-deferred") {
        training::Replay replay; replay.id=id; replay.inputs=queue.solo_inputs(id); replay.network_name="sender2";
        replay.solo_state=training_fixture_state(120); replay.end=122;
        if (phase=="solo-large-reject") {
            replay.solo_state.resize(34*1024*1024);
            if (!net::random_bytes(replay.solo_state.data()+96,replay.solo_state.size()-96)) return 16;
        }
        training::SoloWriter writer; if(!writer.start(replay.inputs,1,121)) return 11;
        writer.frame({{}}); writer.frame({{}}); writer.finish();
        queue.enqueue(std::move(replay));
        if (phase=="solo-packfail") { std::this_thread::sleep_for(std::chrono::seconds(2)); return fs::exists(root/"solo-pending"/id/"job.json") && !fs::exists(root/(id+".zip")) ? 0 : 13; }
        if (phase=="solo-deferred") {
            queue.finish();
            return fs::exists(root/"solo-pending"/id/"job.json") &&
                !fs::exists(root/(id+".zip")) && !fs::exists(root/(id+".received")) ? 0 : 28;
        }
        if (phase=="solo-durable") return fs::exists(root/"solo-pending"/id/"job.json") ? 0 : 12;
    }
    if (phase == "collect") {
        // These copies did not exist at startup: this launch must not upload them.
        fs::create_directories(root);
        const auto inputs = root / "net-game-fixture.inputs";
        net_record::Writer writer;
        if (!writer.start(inputs.string(), 2, 120)) return 4;
        writer.frame(std::vector<net_record::Inputs>(2)); writer.close();
        const auto packed = net::compress(training_fixture_linked(120,2));
        training::copy_write(root / "net-game-fixture.state", {packed.begin(), packed.end()});
        training::copy_write(root / "net-game-fixture.events", "original network timeline\n");
        training::NetworkSource source;
        source.room = "1111111111111111"; source.name = "sender2"; source.seat = 1;
        source.source = training::HostSource::original; source.selected = true;
        if (!training::NetworkCopies::snapshot(inputs, copy, source)) return 5;
        std::this_thread::sleep_for(std::chrono::seconds(2));
        return fs::exists(root / (id + ".zip")) ? 6 : 0;
    }
    if (phase=="locked" || phase=="active" || phase=="nokey") {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        return fs::exists(root / (id + ".zip")) ? 10 : 0;
    }
    for (int i = 0; i < 200; ++i) {
        if (fs::exists(root / (id + ".received"))) return (phase=="deliver" || phase=="solo-deliver" || phase=="solo-live") ? 0 : 7;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (phase.ends_with("reject") && i >= 25 && fs::exists(root / (id + ".zip"))) return 0;
    }
    return 8;
}
