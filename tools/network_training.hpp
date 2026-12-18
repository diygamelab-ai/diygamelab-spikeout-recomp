// DIY delivery copies only. This module never owns, flushes, closes or removes the arcade recorder's files.
#pragma once

#include "delivery_files.hpp"
#include "net/json.hpp"
#include "net/random_bytes.hpp"
#include "net/compress.hpp"
#include "net_record.hpp"
#include "player_report.hpp"
#include <condition_variable>
#include <map>
#include <functional>
#include <thread>

namespace tools::training {
namespace fs = std::filesystem;

enum class HostSource { unknown, diy, original };
struct NetworkSource {
    std::string room, name, host_name;
    uint64_t host_player = 0;
    uint8_t seat = 0, host = 0;
    HostSource source = HostSource::unknown;
    bool selected = false, migration = false, mikhail = false, christmas = false;
    bool may_send() const {
        return selected && !migration && (source == HostSource::original || (source == HostSource::diy && seat == host));
    }
    std::string text() const {
        auto j = net::Json::object();
        j.set("room", room); j.set("sender", name); j.set("seat", int(seat)); j.set("host", int(host));
        // JSON numbers cannot hold all 64-bit player IDs. Use an exact hexadecimal string.
        j.set("host_name", host_name);
        j.set("host_player", lock::hex(reinterpret_cast<const uint8_t*>(&host_player), sizeof host_player));
        j.set("source", source == HostSource::diy ? "diy" : source == HostSource::original ? "original" : "unknown");
        j.set("selected", selected); j.set("migration", migration); j.set("eligible", may_send());
        j.set("mikhail", mikhail); j.set("christmas", christmas);
        return j.dump();
    }
};

using delivery::copy_write;
using delivery::copy_digest;
using delivery::state_frame;
using delivery::network_frame;
using delivery::input_boards;
inline fs::path copy_generation(const fs::path& dir) {
    const auto name=report::detail::read_all(dir/"current");
    if (name.empty()) return dir; // legacy captures are checked, never rewritten
    if (!name.starts_with("generation-") || name.find_first_not_of("generation-0123456789abcdef") != std::string::npos) return {};
    return dir/name;
}
inline bool valid_copy(const fs::path& dir) {
    if (dir.empty()) return false;
    const auto bytes=report::detail::read_all(dir/"replay.inputs");
    const auto range=net::Json::parse(report::detail::read_all(dir/"range.json"));
    uint64_t first=0,last=0;
    const auto complete=net_record::complete_size(bytes,&first,&last);
    if (!range || !complete || complete!=bytes.size() || (*range)["first"].as_number(-1)!=double(first) ||
        (*range)["last"].as_number(-1)!=double(last) || (*range)["complete_bytes"].as_number(-1)!=double(complete)) return false;
    const auto packed=report::detail::read_all(dir/"replay.state");
    const auto state=net::decompress({reinterpret_cast<const uint8_t*>(packed.data()),packed.size()});
    if (!state || network_frame(*state,input_boards(bytes))!=std::optional<uint64_t>(first)) return false;
    const auto manifest=net::Json::parse(report::detail::read_all(dir/"manifest.json"));
    if (!manifest) return dir.filename().string().find("generation-")!=0; // validate legacy range/state, too
    for (const auto* name : {"replay.state","replay.inputs","replay.events","source.json","range.json"}) {
        const auto data=report::detail::read_all(dir/name);
        if ((*manifest)[name].as_string()!=copy_digest(data)) return false;
    }
    return true;
}

// One worker copies only bytes the original writer has already published.
class NetworkCopies {
public:
    explicit NetworkCopies(fs::path root, std::function<bool()> idle = {}, bool completed_only = false)
        : root_(std::move(root)), idle_(std::move(idle)), completed_only_(completed_only), worker_([this](std::stop_token stop) { run(stop); }) {}
    ~NetworkCopies() { finish(); }
    void finish() {
        worker_.request_stop();
        wake_.notify_all();
        if (worker_.joinable()) worker_.join();
    }
    void set_enabled(bool selected) {
        std::lock_guard guard(mutex_);
        for (auto& [key,item]:items_) { item.source.selected=selected; ++item.revision; }
        wake_.notify_all();
    }
    void observe(const fs::path& inputs, NetworkSource source) {
        if (source.seat >= 4) return;
        std::lock_guard guard(mutex_);
        const auto key=source.room+"\n"+inputs.string();
        auto it=items_.find(key);
        if (it==items_.end()) {
            // Track room/host history even before consent, without creating delivery files.
            it=items_.emplace(key,Item{inputs,{},source,{},{},{},0,{}}).first;
        } else {
            const auto& previous=it->second.source;
            source.migration |= previous.migration || previous.host!=source.host ||
                (!previous.host_name.empty() && !source.host_name.empty() && previous.host_name!=source.host_name) ||
                (previous.host_player && source.host_player && previous.host_player!=source.host_player);
            if (source.text()!=previous.text()) { it->second.source=source; ++it->second.revision; }
        }
        wake_.notify_all();
    }
    // Every generation is immutable. The pointer is replaced only after the complete set was written.
    static bool snapshot(const fs::path& inputs,const fs::path& dir,const NetworkSource& source,bool reuse_state=false,
                         std::function<bool(const std::string&)> commit={}, const std::function<bool()>& idle={}, bool final = false) {
        if (idle && !idle()) return false;
        std::error_code error; fs::create_directories(dir,error); if (error) return false;
        const auto previous=copy_generation(dir);
        auto state_path=inputs; state_path.replace_extension(".state");
        std::string state_bytes;
        std::optional<uint64_t> initial_frame;
        if (!reuse_state || previous==dir || !fs::exists(previous/"replay.state")) {
            state_bytes=report::detail::read_all(state_path);
            const auto state=net::decompress({reinterpret_cast<const uint8_t*>(state_bytes.data()),state_bytes.size()});
            if (!state) return false;
            // Read input header now only to select the linked-board parser; complete inputs are read below.
            const auto header=report::detail::read_all(inputs);
            initial_frame=network_frame(*state,input_boards(header));
            if (!initial_frame) return false;
        }
        auto bytes=report::detail::read_all(inputs);
        uint64_t first=0,last=0;
        const auto complete=net_record::complete_size(bytes,&first,&last);
        if (!complete) return false;
        bytes.resize(complete);
        if (!state_bytes.empty()) {
            if (initial_frame!=std::optional<uint64_t>(first)) return false;
        } else {
            const auto prior=net::Json::parse(report::detail::read_all(previous/"range.json"));
            if (!prior || (*prior)["first"].as_number(-1)!=double(first)) return false;
        }
        if (previous!=dir && !previous.empty() && fs::exists(previous/"replay.inputs")) {
            const auto earlier=report::detail::read_all(previous/"replay.inputs");
            // An interrupted read or a changed source must not erase already committed frame coverage.
            if (earlier.empty() || bytes.size()<earlier.size() || bytes.compare(0,earlier.size(),earlier)!=0) return false;
            if (!state_bytes.empty() && state_bytes!=report::detail::read_all(previous/"replay.state")) return false;
        }
        if (idle && !idle()) return false;
        std::array<uint8_t,8> random{}; if (!net::random_bytes(random.data(),random.size())) return false;
        const auto name="generation-"+lock::hex(random.data(),random.size());
        const auto stage=dir/(".staging-"+name), generation=dir/name;
        fs::create_directory(stage,error); if (error) return false;
        auto abandon=[&] { fs::remove_all(stage,error); return false; };
        if (state_bytes.empty()) {
            fs::create_hard_link(previous/"replay.state",stage/"replay.state",error);
            if (error) { error.clear(); fs::copy_file(previous/"replay.state",stage/"replay.state",error); if (error) return abandon(); }
        } else if (!copy_write(stage/"replay.state",state_bytes)) return abandon();
        if (idle && !idle()) return abandon();
        if (!copy_write(stage/"replay.inputs",bytes) || !copy_write(stage/"source.json",source.text())) return abandon();
        auto timeline=inputs; timeline.replace_extension(".events");
        if (idle && !idle()) return abandon();
        if (fs::exists(timeline,error)) {
            auto events=report::detail::read_all(timeline);
            if (events.starts_with("# net-events") && !events.ends_with("\n")) {
                const auto end=events.rfind('\n'); events.resize(end==std::string::npos ? 0 : end+1);
            }
            if (!copy_write(stage/"replay.events",events)) return abandon();
        }
        auto range=net::Json::object(); range.set("first",double(first)); range.set("last",double(last));
        range.set("complete_bytes",double(complete)); range.set("final",final);
        if (!copy_write(stage/"range.json",range.dump())) return abandon();
        auto manifest=net::Json::object();
        for (const auto* file : {"replay.state","replay.inputs","replay.events","source.json","range.json"})
            if (idle && !idle()) return abandon();
            else manifest.set(file,copy_digest(report::detail::read_all(stage/file)));
        if (!copy_write(stage/"manifest.json",manifest.dump())) return abandon();
        fs::rename(stage,generation,error); if (error) return abandon();
        const bool committed=commit ? commit(name) : (copy_write(dir/"source.json",source.text()) && copy_write(dir/"current",name));
        if (!committed) {
            // The rename may have succeeded before a directory-flush failure. Never remove its target.
            if (report::detail::read_all(dir/"current")!=name) fs::remove_all(generation,error);
            return false;
        }
        // Only our previous committed generation is superseded; legacy data and interrupted stages stay intact.
        if (previous!=dir && previous!=generation && !previous.empty()) fs::remove_all(previous,error);
        return true;
    }
private:
    struct Item { fs::path inputs,dir; NetworkSource source; std::string signature,state_signature,metadata;
                  uint64_t revision=0; std::shared_ptr<InstanceLock> active; };
    static std::string stamp(const fs::path& path) {
        std::error_code error; const auto size=fs::file_size(path,error); if (error) return {};
        const auto time=fs::last_write_time(path,error);
        return error ? std::string{} : std::to_string(size)+":"+std::to_string(std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count());
    }
    void run(std::stop_token stop) {
        do {
            std::vector<std::pair<std::string,Item>> items;
            {
                std::unique_lock guard(mutex_);
                wake_.wait_for(guard,stop,std::chrono::seconds(1),[]{return false;});
                if (idle_ && !idle_()) continue;
                for (const auto& [key,item]:items_) items.emplace_back(key,item);
            }
            for (auto& [key,item]:items) try {
                if (idle_ && !idle_()) break;
                // Off stops new generations; known DIY guests do not accumulate held snapshots.
                if (item.dir.empty() && item.source.selected &&
                    !(item.source.source==HostSource::diy && item.source.seat!=item.source.host && !item.source.migration)) {
                    std::array<uint8_t,12> random{};
                    if (!net::random_bytes(random.data(),random.size())) continue;
                    uint32_t suffix=0;
                    for(int i=0;i<4;++i) suffix=(suffix<<8)|random[8+i];
                    const auto id="net-"+lock::hex(random.data(),8)+"-"+std::to_string(uint64_t(suffix)+1);
                    const auto dir=root_/id;
                    std::error_code error;
                    fs::create_directories(dir,error);
                    if(error) continue;
                    auto active=std::make_shared<InstanceLock>(dir/"active.lock",error);
                    if(error) continue;
                    std::lock_guard guard(mutex_);
                    auto& current=items_.at(key);
                    current.dir=item.dir=dir;
                    current.active=item.active=std::move(active);
                }
                if (idle_ && !idle_()) break;
                if (!item.dir.empty() && item.metadata!=item.source.text())
                    copy_write(item.dir/"source.json",item.source.text());
                if (item.dir.empty() || !item.source.selected || (item.source.source==HostSource::diy && item.source.seat!=item.source.host && !item.source.migration)) continue;
                if (completed_only_ && !item.signature.empty() && item.metadata==item.source.text()) continue;
                auto state=item.inputs; state.replace_extension(".state");
                auto events=item.inputs; events.replace_extension(".events");
                const auto state_stamp=stamp(state), signature=stamp(item.inputs)+"/"+state_stamp+"/"+stamp(events);
                if (signature==item.signature && item.metadata==item.source.text()) continue;
                snapshot(item.inputs,item.dir,item.source,!item.state_signature.empty() && state_stamp==item.state_signature,
                    [&](const std::string& generation) {
                        std::lock_guard guard(mutex_); auto& current=items_.at(key);
                        if (current.revision!=item.revision || !current.source.selected || (idle_ && !idle_())) return false;
                        if (!copy_write(item.dir/"current",generation)) return false;
                        current.signature=signature; current.state_signature=state_stamp; current.metadata=item.source.text();
                        return true;
                    }, idle_, completed_only_);
            } catch (const std::exception& error) { std::printf("network training copy retained: %s\n",error.what()); }
        } while (!stop.stop_requested());
    }
    fs::path root_;
    std::function<bool()> idle_;
    const bool completed_only_;
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::map<std::string,Item> items_;
    std::jthread worker_;
};
} // namespace tools::training
