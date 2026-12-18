#pragma once
// DIY private sender packaging; original report helpers remain unchanged.
#include "player_report.hpp"
#include "diy_report_stream.hpp"
#include <map>
namespace tools::report {

// Use only the original saver's completion line. Match it to exactly one error
// with the queued match ID in this run's log, never to the latest file on disk.
inline std::string communication_snapshot_name(std::istream& log, const std::string& game,
                                                const std::string& detail,
                                                const std::function<bool()>& idle) {
    const std::string error = "spikeout: " + detail + " [room/round/seat ";
    const std::string saved = " saved (" + detail + "; ";
    constexpr std::string_view prefix = "problem: problem-";
    constexpr std::string_view kind = "-comm-error";
    bool same_game = false;
    std::string candidate;
    std::map<std::string, unsigned> completed;
    for (std::string line; (!idle || idle()) && std::getline(log, line);) {
        std::string_view text = line;
        if (text.starts_with("["))
            if (const auto end = text.find("] "); end != text.npos) text.remove_prefix(end + 2);
        if (text.starts_with(error)) {
            if (same_game || text.substr(error.size()) != game + "]") return {};
            same_game = true;
            continue;
        }
        const auto marker = text.find(" saved (");
        if (!text.starts_with(prefix) || marker == text.npos) continue;
        const auto stamp = text.substr(prefix.size(), marker - prefix.size());
        if (!stamp.ends_with(kind) || stamp.size() != 15 + kind.size() || stamp[8] != '-' ||
            stamp.substr(0, 8).find_first_not_of("0123456789") != stamp.npos ||
            stamp.substr(9, 6).find_first_not_of("0123456789") != stamp.npos)
            continue;
        const auto name = "problem-" + std::string(stamp) + ".zip.locked";
        ++completed[name];
        if (!text.substr(marker).starts_with(saved)) continue;
        if (!same_game || !candidate.empty()) return {};
        candidate = name;
    }
    return same_game && !candidate.empty() && completed[candidate] == 1 && (!idle || idle())
        ? candidate : std::string{};
}

inline std::filesystem::path communication_snapshot(const std::string& folder,
    const std::string& game, const std::string& detail, const std::function<bool()>& idle) {
    if (game.empty() || detail.empty()) return {};
    // The original saver can still be flushing when the player leaves immediately.
    // Wait only on the existing report worker. Its normal game-idle gate also cancels this wait.
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    const std::string marker = "-comm-error saved (" + detail + "; ";
    do {
        if (idle && !idle()) return {};
        const auto lines = last_lines();
        if (std::any_of(lines.begin(), lines.end(), [&](const auto& line) { return line.find(marker) != line.npos; }))
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    } while (std::chrono::steady_clock::now() < until);
    if (idle && !idle()) return {};
    std::ifstream log(detail::utf8(folder + detail::log().name));
    const auto name = communication_snapshot_name(log, game, detail, idle);
    if (name.empty()) return {};
    const auto path = detail::utf8(folder + "saves/" + name);
    std::error_code error;
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path, error)) ||
        std::filesystem::file_size(path, error) <= lock::kHead || error) return {};
    std::array<char, sizeof lock::kMagic> magic{};
    std::ifstream input(path, std::ios::binary);
    if (!input.read(magic.data(), magic.size()) ||
        !std::equal(magic.begin(), magic.end(), std::begin(lock::kMagic))) return {};
    return path;
}

inline SavedReport make_stream_report(const std::string& folder, const std::string& about, const std::string& words,
                               const ReportReplay* replay, const std::optional<lock::Key>& owner,
                               std::string no_replay = {}, std::filesystem::path zip = {}, bool system_already_collected = false,
                               bool automatic = false, const std::function<bool()>& idle = {},
                               const std::filesystem::path& snapshot = {}) {
    if (idle && !idle()) return {};
    namespace fs = std::filesystem;
    std::fflush(stdout);
    std::vector<std::pair<std::string, std::string>> files;
    files.push_back({"system.txt", detail::scrubbed(system_already_collected ? about : about + system_lines() + controllers_now())});
    if (!words.empty()) files.push_back({"what-happened.txt", detail::scrubbed(words)}); // (the player's words)
    const std::string this_log = detail::log().name; // (spikeout.log, or this run's own when that was in use)
    std::vector<std::string> names{this_log};
    if (automatic) {
        std::string tail;
        for (const std::string& line : last_lines()) tail += line + "\n";
        files.push_back({this_log, detail::scrubbed(tail)});
        names.clear();
    } else {
        for (int i = 1; i <= kOldLogs; ++i) names.push_back(old_log_name(i));
        names.push_back("settings.ini");
    }
    for (const std::string& name : names) {
        const fs::path p = detail::utf8(folder + name);
        std::error_code ec;
        if (fs::exists(p, ec)) files.push_back({name, detail::scrubbed(detail::read_all(p))});
    }
    // (this run's network timeline: when each player's inputs came, net/event_log.hpp)
    if (std::string ev = net::events::text(); !ev.empty()) {
        constexpr std::size_t timeline_limit = 2u << 20;
        if (automatic && ev.size() > timeline_limit) ev.erase(0, ev.size() - timeline_limit);
        files.push_back({"net-events.txt", detail::scrubbed(ev)});
    }
    std::vector<fs::path> crashes; // (the newest two crashes' files)
    std::error_code ec;
    for (const auto& f : fs::directory_iterator(detail::utf8(folder), ec))
        if (!automatic && f.path().filename().string().rfind("crash-", 0) == 0) crashes.push_back(f.path());
    std::sort(crashes.begin(), crashes.end());
    std::size_t texts = 0;
    uintmax_t attached_dumps = 0;
    for (auto it = crashes.rbegin(); it != crashes.rend() && texts < 2; ++it) {
        const bool text = it->extension() == ".txt";
        if (text) ++texts;
        if (system_already_collected && !text) {
            std::error_code file_error;
            const auto size = fs::file_size(*it, file_error);
            constexpr uintmax_t max_dumps = 4 * 1024 * 1024;
            if (file_error || size > max_dumps - attached_dumps) continue;
            attached_dumps += size;
        }
        files.push_back({it->filename().string(), text ? detail::scrubbed(detail::read_all(*it)) : detail::read_all(*it)});
    }
    SavedReport saved;
    std::string status = no_replay.empty() ? "No replay selected" : std::move(no_replay);
    if (zip.empty()) zip = detail::utf8(folder + "spikeout-report-" + detail::stamp() + ".zip");
    const auto work=std::filesystem::path(zip.string()+".files");
    struct Cleanup { fs::path path;~Cleanup(){std::error_code ec;fs::remove_all(path,ec);} } cleanup{work};
    std::vector<diy_report_stream::Entry> entries;
    try {
        diy_report_stream::require(!idle || idle());
        fs::create_directories(work);fs::permissions(work,fs::perms::owner_all,fs::perm_options::replace);
        if(replay) {
            status="Replay could not be attached";
            if(!owner)status="Replay encryption key unavailable";
            else {
                auto state=replay->inputs;state.replace_extension(".state");
                const auto range=diy_report_stream::input_range(replay->inputs);
                const auto unpacked=diy_report_stream::state_bytes(state, idle);
                const bool paired=range.bytes && delivery::network_frame(unpacked,range.boards)==std::optional<uint64_t>(range.first);
                if(paired) {
                    auto add=[&](const fs::path& source,uint64_t count) {
                        const auto name=source.filename().string()+".locked";const auto target=work/name;
                        diy_report_stream::crypt_file(source,target,*owner,count,idle);
                        entries.push_back({name,{},target});
                    };
                    add(replay->inputs,range.bytes);add(state,fs::file_size(state));
                    auto events=replay->inputs;events.replace_extension(".events");
                    if(fs::exists(events)&&fs::file_size(events))add(events,fs::file_size(events));
                    saved.first=range.first;saved.last=range.last;saved.attached=true;
                    status=replay->label()+"\nAvailable replay frames "+std::to_string(saved.first)+"-"+std::to_string(saved.last)+"; not a whole-game completeness confirmation";
                } else status="Replay files missing or incomplete";
            }
        }
        if (saved.attached && !snapshot.empty())
            entries.push_back({"comm-error-snapshot.zip.locked", {}, snapshot});
        files.emplace_back("replay.txt",status+"\n");
        for(auto& [name,text]:files)entries.push_back({std::move(name),std::move(text),{}});
        if(diy_report_stream::zip64(zip,std::move(entries),idle))saved.zip=zip;
    } catch(const std::exception&) {saved.attached=false;status="Replay files missing, incomplete, or could not be encrypted";}

    saved.replay_status = std::move(status);
    return saved;
}

}
