#pragma once

#include "net_record.hpp"
#include "player_report.hpp"

#ifdef SPIKEOUT_LOBBY
#include "net/ca_file.hpp"
#include "net/json.hpp"
#include <curl/curl.h>
#endif

#include <limits>
#include <memory>
#include <stop_token>

namespace tools::diy_manual_report {

namespace fs = std::filesystem;
namespace diagnostics = tools::report;

inline constexpr std::size_t kLimit = 32u * 1024 * 1024;
inline constexpr std::string_view kReplayRecipient =
    "d9fd33824dd89b0af6c56e51ab51e0386a2a13414435cb183a231ad6faff384b";
inline constexpr std::string_view kOrigin = "https://spikeout-support.diygamelab.com";

struct Receipt {
    std::string message;
    int number = 0;
};

inline std::vector<fs::path> replays(const std::string& folder) {
    std::vector<fs::path> result;
    std::error_code error;
    for (fs::directory_iterator it(diagnostics::detail::utf8(folder + "saves/"), error), end;
         !error && it != end; it.increment(error)) {
        const auto& path = it->path();
        if (path.extension() != ".inputs" || !path.stem().string().starts_with("net-game-")) continue;
        auto state = path;
        state.replace_extension(".state");
        std::error_code file_error;
        if (fs::is_regular_file(state, file_error)) result.push_back(path);
    }
    std::sort(result.rbegin(), result.rend());
    return result;
}

inline std::string read_bounded(const fs::path& path, std::size_t limit, bool tail = false) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto length = file.tellg();
    if (length <= 0) return {};
    const auto size = static_cast<uintmax_t>(length);
    if (size > limit && !tail) return {};
    const auto count = static_cast<std::size_t>(std::min<uintmax_t>(size, limit));
    file.seekg(static_cast<std::streamoff>(size - count));
    std::string bytes(count, '\0');
    return file.read(bytes.data(), static_cast<std::streamsize>(count)) ? bytes : std::string{};
}

#ifdef SPIKEOUT_LOBBY
inline Receipt send(const std::string& folder, const std::string& about, const std::string& description,
                    const fs::path& replay, const std::optional<lock::Key>& key, const std::string& version,
                    std::stop_token stop, std::string_view origin = kOrigin) {
    if (stop.stop_requested()) return {"Private report cancelled."};
    std::array<uint8_t, 16> random{};
    if (!lock::random_bytes(random.data(), random.size())) return {"Couldn't prepare the private report."};
    const std::string id = lock::hex(random.data(), random.size());
    const auto directory = diagnostics::detail::utf8(folder) / (".diy-report-" + id);
    std::error_code error;
    if (!fs::create_directory(directory, error)) return {"Couldn't prepare the private report."};
    const auto zip = directory / "report.zip";
    struct Cleanup {
        fs::path zip;
        ~Cleanup() {
            std::error_code ignored;
            fs::remove(zip, ignored);
            fs::remove(zip.parent_path(), ignored);
        }
    } cleanup{zip};

    std::vector<std::pair<std::string, std::string>> files{
        {"system.txt", diagnostics::detail::scrubbed(about)},
        {"what-happened.txt", diagnostics::detail::scrubbed(description)},
    };
    const auto log = diagnostics::detail::utf8(folder + diagnostics::detail::log().name);
    if (auto text = read_bounded(log, 1024 * 1024, true); !text.empty())
        files.emplace_back("spikeout.log", diagnostics::detail::scrubbed(std::move(text)));

    std::string recording = "logs";
    std::string range = "0-0";
    if (!replay.empty()) {
        if (!key) return {"Replay encryption key unavailable."};
        const auto input_size = fs::file_size(replay, error);
        if (error || input_size > kLimit) return {"The selected replay is unavailable or exceeds the report size limit."};
        net_record::Reader inputs;
        const auto utf8 = replay.u8string();
        if (!inputs.load(std::string(utf8.begin(), utf8.end())).empty() || !inputs.frames() || inputs.end() <= inputs.first)
            return {"The selected replay is unavailable or exceeds the report size limit."};
        recording = replay.stem().string();
        if (recording.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") != std::string::npos)
            return {"The selected replay is unavailable or exceeds the report size limit."};
        range = std::to_string(inputs.first) + "-" + std::to_string(inputs.end() - 1);
        std::size_t replay_size = 0;
        for (const char* extension : {".inputs", ".state"}) {
            auto part = replay;
            part.replace_extension(extension);
            const auto bytes = read_bounded(part, kLimit - replay_size);
            if (bytes.empty() || stop.stop_requested())
                return {"The selected replay is unavailable or exceeds the report size limit."};
            replay_size += bytes.size();
            const auto locked = lock::seal(std::vector<uint8_t>(bytes.begin(), bytes.end()), *key);
            if (locked.empty()) return {"Couldn't encrypt the selected replay."};
            files.emplace_back(part.filename().string() + ".locked", std::string(locked.begin(), locked.end()));
        }
    }
    if (!diagnostics::detail::write_zip(zip, files)) return {"Couldn't prepare the private report."};
    const auto body = read_bounded(zip, kLimit);
    if (body.empty()) return {"The report exceeds the service size limit. Try sending logs only."};
    if (stop.stop_requested()) return {"Private report cancelled."};

    static const bool curl_ready = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
    if (!curl_ready) return {"Private report could not be sent."};
    const std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
    if (!curl) return {"Private report could not be sent."};

    struct Headers {
        curl_slist* list = nullptr;
        ~Headers() { curl_slist_free_all(list); }
        bool append(const std::string& line) {
            if (auto* next = curl_slist_append(list, line.c_str())) {
                list = next;
                return true;
            }
            return false;
        }
    } headers;
    for (const auto& line : {std::string("Content-Type: application/zip"), "X-Report-Case: " + id,
                             "X-Report-Request: " + id, "X-Report-Recording: " + recording,
                             "X-Report-Range: " + range, std::string("X-Report-Final: 1"),
                             "X-Report-Version: " + version}) {
        if (!headers.append(line)) return {"Private report could not be sent."};
    }

    const auto endpoint = std::string(origin) + "/v1/reports";
    std::string reply;
    curl_easy_setopt(curl.get(), CURLOPT_URL, endpoint.c_str());
    curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers.list);
    curl_easy_setopt(curl.get(), CURLOPT_USERAGENT, "spikeout-recomp");
    curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, body.data());
    curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(body.size()));
    curl_easy_setopt(curl.get(), CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl.get(), CURLOPT_XFERINFODATA, &stop);
    curl_easy_setopt(curl.get(), CURLOPT_XFERINFOFUNCTION,
        +[](void* data, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
            return static_cast<const std::stop_token*>(data)->stop_requested() ? 1 : 0;
        });
    curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION,
        +[](char* bytes, std::size_t size, std::size_t count, void* data) -> std::size_t {
            auto& output = *static_cast<std::string*>(data);
            const auto length = size * count;
            if (length > 16 * 1024 - output.size()) return 0;
            output.append(bytes, length);
            return length;
        });
    curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &reply);
    curl_easy_setopt(curl.get(), CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_REVOKE_BEST_EFFORT | CURLSSLOPT_NATIVE_CA));
    net::set_ca_file(curl.get());

    const auto result = curl_easy_perform(curl.get());
    long status = 0;
    curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &status);
    const auto answer = net::Json::parse(reply);
    if (result == CURLE_OK && (status == 200 || status == 201) && answer && (*answer)["request"].as_string() == id) {
        const auto number = (*answer)["number"].as_number();
        if (number > 0 && number <= std::numeric_limits<int>::max() && static_cast<int>(number) == number)
            return {"Private report sent", static_cast<int>(number)};
    }
    return {"Private report could not be sent."};
}
#endif

} // namespace tools::diy_manual_report
