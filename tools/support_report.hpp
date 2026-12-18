#pragma once

#include "net/random_bytes.hpp"
#include "diy_support_report.hpp"

#include <condition_variable>
#include <cstdlib>
#include <sstream>
#include <array>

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
    std::error_code ec;
    fs::create_directories(path.parent_path(),ec);
    return !ec && delivery::copy_write(path,data);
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
    std::string digest;
    uint64_t size = 0;

    std::string encode() const {
        std::ostringstream out;
        out << request << ' ' << recording << ' ' << first << ' ' << last << ' ' << final
            << ' ' << number << ' ' << (confirmed_at.empty() ? "-" : confirmed_at) << ' ' << version;
        if (automatic || !game.empty() || !digest.empty()) out << ' ' << automatic << ' ' << (game.empty() ? "-" : game);
        if (!digest.empty()) out << ' ' << digest << ' ' << size;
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
    in >> d.digest >> d.size;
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

// Always upload this immutable DIY package, never reopen the original recording on retry.
inline std::optional<int> upload_package(const fs::path& zip, const std::string& match, Delivery& pending,
                                        const std::function<void()>& verifying = {}, const std::function<bool()>& idle = {}) {
    if ((idle && !idle()) || (pending.automatic && pending.recording=="logs")) return {};
    std::ifstream file(zip, std::ios::binary);
    if (!file) return {};
    crypto_blake2b_ctx hash; crypto_blake2b_init(&hash,64);
    std::array<char,64*1024> buffer;
    uint64_t total=0;
    while(file.read(buffer.data(),buffer.size()) || file.gcount()) {
        if (idle && !idle()) return {};
        crypto_blake2b_update(&hash,reinterpret_cast<const uint8_t*>(buffer.data()),file.gcount());
        total+=static_cast<uint64_t>(file.gcount());
    }
    if(!file.eof() || !total) return {};
    std::array<uint8_t,64> digest{}; crypto_blake2b_final(&hash,digest.data());
    const auto checksum=lock::hex(digest.data(),digest.size());
    if(!pending.digest.empty() && (pending.digest!=checksum || pending.size!=total)) return {};
    pending.digest=checksum; pending.size=total;
    if(!write(zip.parent_path()/"pending",pending.encode())) return {};
    auto transfer=[&](uint64_t offset,const std::string* part=nullptr) {
        if (idle && !idle()) return std::optional<net::report::SupportReceipt>{};
        return net::report::support_part(match,pending.request,pending.recording,range(pending),pending.final,
            pending.version,pending.game,checksum,total,offset,part,idle);
    };
    auto received=transfer(0);
    if(!received) return {};
    while(!received->complete && received->next<total) {
        const uint64_t offset=received->next;
        const auto count=std::min<uint64_t>(net::report::kReportPartLimit,total-offset);
        std::string part(static_cast<size_t>(count),'\0');
        file.clear(); file.seekg(static_cast<std::streamoff>(offset));
        if(!file.read(part.data(),static_cast<std::streamsize>(count))) return {};
        received=transfer(offset,&part);
        if(!received || received->next!=offset+count) return {};
    }
    if(received && !received->complete && received->next==total && verifying)verifying();
    while(received && !received->complete && received->next==total) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        received=transfer(total);
    }
    return received->complete && received->next==total ? std::optional<int>(received->number) : std::nullopt;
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
              std::optional<lock::Key> key, std::string about, std::string words, std::string version,
              std::function<bool()> idle = {}, std::function<void()> deferred = {}) {
        if (status->busy.exchange(true)) return;
        {
            std::lock_guard guard(status->lock);
            status->text = "Preparing and sending report...";
            status->preparing = true;
        }
        status->changed = true;
        std::thread([state = status, folder, match, replay, candidate, key, about, words, version, idle, deferred] {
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
                if (idle && !idle()) {
                    if (deferred) deferred();
                    prepared();
                    state->busy = false;
                    return;
                }
                auto pending = read(pending_path);
                if (pending.request.empty()) {
                    pending = candidate;
                    pending.request = new_id();
                    pending.version = version;
                    fs::create_directories(dir);
                    auto preparing=dir/"report-preparing.zip";
                    bool paused = false;
                    const auto may_prepare = [&] {
                        if (idle && !idle()) paused = true;
                        return !paused;
                    };
                    // The attachment receiver is local-only until a Support deployment is authorized.
                    const char* test_support = std::getenv("SPIKEOUT_TEST_SUPPORT_URL");
                    const std::string_view origin = test_support ? test_support : "";
                    const bool local_support = origin.starts_with("http://127.0.0.1:") &&
                        origin.size() > 17 && origin.find_first_not_of("0123456789", 17) == origin.npos;
                    const auto snapshot = local_support && pending.automatic && replay
                        ? report::communication_snapshot(folder, pending.game, words, may_prepare)
                        : fs::path{};
                    auto saved = report::make_stream_report(folder, about, words, replay ? &*replay : nullptr,
                                                           key, {}, preparing, true, pending.automatic, may_prepare, snapshot);
                    if (!may_prepare() && deferred) deferred();
                    if (!saved.attached) pending.recording="logs";
                    pending.first = saved.first;
                    pending.last = saved.last;
                    if (paused || pending.request.empty() || saved.zip.empty() || (pending.automatic && !replay) || (replay && !saved.attached))
                        text = "Could not prepare the report or its replay";
                    else if (saved.attached && !has_new_data(read(dir / "received"), pending))
                        text = "No new recording data to send";
                    else if (!delivery::sync_file(preparing) || !write(pending_path, pending.encode()) ||
                             !delivery::publish_file(preparing,zip))
                        text = "Could not save the report for retry";
                }
                prepared();
                if (text.empty() && (!idle || idle())) {
                    // Recover shutdown after the durable pending record but before ZIP publication.
                    if (!fs::exists(zip) && fs::exists(dir/"report-preparing.zip"))
                        delivery::publish_file(dir/"report-preparing.zip",zip);
                    const auto answer = upload_package(zip,match,pending,[&] {
                        std::lock_guard guard(state->lock);
                        state->text="Upload sent; waiting for complete server verification.";
                        state->changed=true;
                    }, idle);
                    if (!answer) text = "Report kept locally for retry; complete delivery not confirmed.";
                    else {
                        pending.number = *answer;
                        pending.confirmed_at = report::detail::stamp();
                        const auto received_path = dir / "received";
                        const bool already_confirmed = pending.automatic && read(received_path).request == pending.request;
                        if (write(received_path, pending.encode())) {
                            confirmed_automatic = pending.automatic && !already_confirmed;
                            std::error_code ec;
                            fs::remove(pending_path, ec);
                            if (!ec) fs::remove(zip, ec);
                            text = "Received report #" + std::to_string(*answer) + (pending.recording=="logs" ? " (logs only; no replay)" : " (available replay frames " + range(pending) + "; not the whole game)");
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
