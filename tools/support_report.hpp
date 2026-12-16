#pragma once

#include "net/random_bytes.hpp"
#include "player_report.hpp"

#include <condition_variable>
#include <sstream>

namespace tools::support_report {

namespace fs = std::filesystem;

inline std::string new_id() {
    uint8_t random[16];
    if (!net::random_bytes(random, sizeof random)) return {};
    std::string id;
    constexpr char hex[] = "0123456789abcdef";
    for (const auto byte : random) {
        id += hex[byte >> 4];
        id += hex[byte & 15];
    }
    return id;
}

inline bool valid_id(const std::string& id) {
    return id.size() == 32 && id.find_first_not_of("0123456789abcdef") == std::string::npos;
}

inline bool write(const fs::path& path, const std::string& data) {
    auto temp = path;
    temp += ".tmp";
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec) return false;
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out << data;
    out.close();
    if (out) {
        fs::rename(temp, path, ec);
        if (!ec) return true;
    }
    fs::remove(temp, ec);
    return false;
}

inline fs::path match_path(fs::path recording) {
    return recording.replace_extension(".support-match");
}

inline std::string match_for(const fs::path& recording) {
    std::istringstream fields(report::detail::read_all(match_path(recording)));
    std::string id;
    fields >> id;
    if (valid_id(id)) return id;
    id = new_id();
    return !id.empty() && write(match_path(recording), id) ? id : "";
}

inline std::string game_for(const fs::path& recording) {
    std::istringstream fields(report::detail::read_all(match_path(recording)));
    std::string id, game;
    fields >> id >> game;
    return valid_id(id) ? game : std::string();
}

struct Delivery {
    std::string request, recording;
    uint64_t first = 0, last = 0;
    bool final = false;
    int number = 0;
    std::string confirmed_at, version, game;
    bool automatic = false;

    std::string encode() const {
        std::ostringstream out;
        out << request << ' ' << recording << ' ' << first << ' ' << last << ' ' << final
            << ' ' << number << ' ' << (confirmed_at.empty() ? "-" : confirmed_at) << ' ' << version;
        if (automatic || !game.empty()) out << ' ' << automatic << ' ' << (game.empty() ? "-" : game);
        out << '\n';
        return out.str();
    }
};

inline Delivery read(const fs::path& path) {
    std::istringstream in(report::detail::read_all(path));
    Delivery d;
    if (!(in >> d.request >> d.recording >> d.first >> d.last >> d.final >> d.number >> d.confirmed_at >> d.version) ||
        !valid_id(d.request)) return {};
    in >> d.automatic >> d.game; // optional for older pending reports
    if (d.game == "-") d.game.clear();
    return d;
}

inline fs::path case_path(const std::string& folder, const std::string& match) {
    return report::detail::utf8(folder + "support-reports/" + match);
}

inline std::string range(const Delivery& d) {
    return std::to_string(d.first) + "-" + std::to_string(d.last);
}

inline bool has_new_data(const Delivery& sent, const Delivery& current) {
    return !sent.final && (!sent.number || current.final || current.recording > sent.recording ||
                           (current.recording == sent.recording && current.last > sent.last));
}

} // namespace tools::support_report

namespace tools::support_report {

class Sender {
public:
    // The automatic snapshot must finish writing before shutdown cancels uploads.
    void wait_until_prepared() {
        std::unique_lock guard(status->lock);
        status->prepared.wait(guard, [this] { return !status->preparing; });
    }

    bool take_automatic_confirmation() {
        std::lock_guard guard(status->lock);
        if (!status->automatic_confirmations) return false;
        --status->automatic_confirmations;
        return true;
    }

    struct Status {
        std::atomic<bool> busy{false}, changed{false};
        std::mutex lock;
        std::condition_variable prepared;
        bool preparing = false;
        unsigned automatic_confirmations = 0;
        std::string text;
    };

    std::shared_ptr<Status> status = std::make_shared<Status>();

    void send(std::string folder, std::string match, std::optional<report::ReportReplay> replay, Delivery candidate,
              std::optional<lock::Key> key, std::string about, std::string words, std::string version) {
        if (status->busy.exchange(true)) return;
        {
            std::lock_guard guard(status->lock);
            status->text = "Preparing and sending report...";
            status->preparing = true;
        }
        status->changed = true;
        std::thread([state = status, folder, match, replay, candidate, key, about, words, version] {
            const auto dir = case_path(folder, match);
            const auto pending_path = dir / "pending";
            const auto zip = dir / "report.zip";
            std::string text;
            bool confirmed_automatic = false;
            auto prepared = [&state] {
                {
                    std::lock_guard guard(state->lock);
                    state->preparing = false;
                }
                state->prepared.notify_all();
            };
            try {
                auto pending = read(pending_path);
                if (pending.request.empty()) {
                    pending = candidate;
                    pending.request = new_id();
                    pending.version = version;
                    fs::create_directories(dir);
                    auto saved = report::make_report(folder, about, words, replay ? &*replay : nullptr, key, {}, zip, true, pending.automatic);
                    std::error_code size_error;
                    if (pending.automatic && replay &&
                        (!saved.attached || fs::file_size(zip, size_error) > net::report::kSupportZipLimit)) {
                        pending.recording = "logs";
                        saved = report::make_report(folder, about, words, nullptr, key, "Replay unavailable for automatic delivery", zip, true, true);
                    }
                    pending.first = saved.first;
                    pending.last = saved.last;
                    if (pending.request.empty() || saved.zip.empty() || (replay && !saved.attached && !pending.automatic))
                        text = "Could not prepare the report or its replay";
                    else if (saved.attached && !has_new_data(read(dir / "received"), pending))
                        text = "No new recording data to send";
                    else if (!write(pending_path, pending.encode()))
                        text = "Could not save the report for retry";
                }
                prepared();
                if (text.empty()) {
                    const auto answer = net::report::send_support(report::detail::read_all(zip), match, pending.request,
                        pending.recording, range(pending), pending.final, pending.version, pending.game);
                    if (!answer.ok) text = "Report kept for retry. " + answer.error;
                    else {
                        pending.number = answer.number;
                        pending.confirmed_at = report::detail::stamp();
                        const auto received_path = dir / "received";
                        const bool already_confirmed = pending.automatic && read(received_path).request == pending.request;
                        if (write(received_path, pending.encode())) {
                            confirmed_automatic = pending.automatic && !already_confirmed;
                            std::error_code ec;
                            fs::remove(pending_path, ec);
                            if (!ec) fs::remove(zip, ec);
                            text = "Received: report #" + std::to_string(answer.number);
                        } else {
                            text = "Received. Retry to recover the confirmation on this computer.";
                        }
                    }
                }
            } catch (const std::exception&) {
                prepared();
                text = "Could not send the report. Check the local data folder and try again.";
            }
            {
                std::lock_guard guard(state->lock);
                state->text = std::move(text);
                if (confirmed_automatic) ++state->automatic_confirmations;
            }
            state->busy = false;
            state->changed = true;
        }).detach();
    }
};

} // namespace tools::support_report
