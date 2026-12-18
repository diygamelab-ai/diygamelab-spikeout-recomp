// A bug report to GitHub: src/net/report.hpp.
#include "net/report.hpp"
#include "net/ca_file.hpp"
#include "net/json.hpp"

#include <cstdlib>
#include <charconv>
#include <curl/curl.h>

namespace net::report {

namespace {

struct Cancellation {
    std::stop_token stop;
    const std::atomic<bool>& enabled;
    const std::function<bool()>& idle;
};

struct Http {
    long status = 0;
    std::string text, error;
};

std::size_t keep(char* data, std::size_t size, std::size_t n, void* user) {
    auto& output = *static_cast<std::string*>(user);
    if (size * n > 1024 * 1024 - output.size()) return 0;
    output.append(data, size * n);
    return size * n;
}

Http request(const std::string& method, const std::string& url, const std::string& body, const std::string& type,
             const std::string& token, const std::vector<std::string>& extra = {},
             const Cancellation* cancel = nullptr) {
    static const bool ready = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
    (void)ready;
    Http a;
    CURL* c = curl_easy_init();
    if (!c) {
        a.error = "no connection";
        return a;
    }
    curl_slist* headers = curl_slist_append(nullptr, "Accept: application/json");
    if (!type.empty()) headers = curl_slist_append(headers, ("Content-Type: " + type).c_str());
    if (!token.empty()) headers = curl_slist_append(headers, ("Authorization: Bearer " + token).c_str());
    headers = curl_slist_append(headers, "X-GitHub-Api-Version: 2022-11-28");
    for (const auto& value : extra) headers = curl_slist_append(headers, value.c_str());
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, method.c_str());
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "spikeout-recomp");
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 60L);
    if (cancel) {
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(c, CURLOPT_XFERINFODATA, cancel);
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, +[](void* data, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
            const auto& state = *static_cast<const Cancellation*>(data);
            return state.stop.stop_requested() || !state.enabled || (state.idle && !state.idle()) ? 1 : 0;
        });
    }
    curl_easy_setopt(c, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_REVOKE_BEST_EFFORT | CURLSSLOPT_NATIVE_CA));
    set_ca_file(c);
    if (!body.empty()) {
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, body.data());
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(body.size()));
    }
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, keep);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &a.text);
    if (const CURLcode r = curl_easy_perform(c); r != CURLE_OK) a.error = curl_easy_strerror(r);
    else curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &a.status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(c);
    return a;
}

constexpr char kRepository[] = "diygamelab-ai/diygamelab-spikeout-recomp";
#ifdef SPIKEOUT_REPORT_TESTING
std::string github_endpoint(const char* variable, const char* fallback) {
    const std::string endpoint = std::getenv(variable) ? std::getenv(variable) : "";
    return endpoint.starts_with("http://127.0.0.1:") ? endpoint : fallback;
}
std::string api() { return github_endpoint("SPIKEOUT_GITHUB_API", "https://api.github.com"); }
std::string web() { return github_endpoint("SPIKEOUT_GITHUB_WEB", "https://github.com"); }
#else
std::string api() { return "https://api.github.com"; }
std::string web() { return "https://github.com"; }
#endif

std::string answer_error(const Http& a, const char* who) {
    if (!a.error.empty()) return "no connection to " + std::string(who) + " (" + a.error + ")";
    if (const auto j = Json::parse(a.text); j && j->is_object()) {
        if (const std::string& m = (*j)["message"].as_string(); !m.empty()) return std::string(who) + ": " + m; // (GitHub's)
    }
    return std::string(who) + " answered " + std::to_string(a.status);
}

} // namespace

bool available() { return false; }
bool can_log_in() { return SPIKEOUT_DIY_REPORT_CLIENT_ID[0] != '\0'; }

DeviceCode login_start() {
    if (!can_log_in()) return {{}, {}, {}, "GitHub reporting is disabled"};
    DeviceCode d;
    const std::string id = SPIKEOUT_DIY_REPORT_CLIENT_ID;
    const Http a = request("POST", web() + "/login/device/code", "client_id=" + id, "application/x-www-form-urlencoded", {});
    const auto j = Json::parse(a.text);
    if (a.error.empty() && a.status == 200 && j && !(*j)["device_code"].as_string().empty()) {
        d.device_code = (*j)["device_code"].as_string();
        d.user_code = (*j)["user_code"].as_string();
        d.verification_uri = (*j)["verification_uri"].as_string();
        d.interval = static_cast<int>((*j)["interval"].as_number(5));
        d.expires_in = static_cast<int>((*j)["expires_in"].as_number(900));
    } else {
        d.error = answer_error(a, "GitHub");
    }
    return d;
}

Poll login_poll(const std::string& device_code) {
    if (!can_log_in()) return {};
    Poll p;
    const std::string id = SPIKEOUT_DIY_REPORT_CLIENT_ID;
    const Http a = request("POST", web() + "/login/oauth/access_token",
                             "client_id=" + id + "&device_code=" + device_code +
                                 "&grant_type=urn:ietf:params:oauth:grant-type:device_code",
                             "application/x-www-form-urlencoded", {});
    const auto j = Json::parse(a.text);
    if (!a.error.empty() || !j || !j->is_object()) {
        p.error = answer_error(a, "GitHub");
        return p;
    }
    if (const std::string& token = (*j)["access_token"].as_string(); !token.empty()) {
        p.state = Poll::State::done, p.token = token;
        return p;
    }
    const std::string& e = (*j)["error"].as_string();
    p.state = e == "authorization_pending" ? Poll::State::pending
            : e == "slow_down"             ? Poll::State::slow_down
            : e == "access_denied"         ? Poll::State::denied
            : e == "expired_token"         ? Poll::State::expired
                                           : Poll::State::failed;
    if (p.state == Poll::State::failed) p.error = "GitHub: " + ((*j)["error_description"].as_string().empty() ? e : (*j)["error_description"].as_string());
    return p;
}

std::string login_name(const std::string& token, std::string* error) {
    if (!can_log_in()) {
        if (error) *error = "GitHub reporting is disabled";
        return {};
    }
    const Http a = request("GET", api() + "/user", {}, {}, token);
    const auto j = Json::parse(a.text);
    if (a.error.empty() && a.status == 200 && j) return (*j)["login"].as_string();
    if (error) *error = answer_error(a, "GitHub");
    return {};
}

Sent send_as_user(const Report& r, const std::string& token) {
    if (!can_log_in()) return {false, 0, {}, "GitHub reporting is disabled"};
    Sent s;
    Json issue = Json::object();
    issue.set("title", r.title);
    issue.set("body", r.body);
    const Http a = request("POST", api() + "/repos/" + kRepository + "/issues", issue.dump(),
                             "application/json", token);
    const auto j = Json::parse(a.text);
    if (!a.error.empty() || a.status != 201 || !j || (*j)["number"].as_number() <= 0) {
        s.error = a.status == 401 ? "your GitHub login has run out: log in again" : answer_error(a, "GitHub");
        return s;
    }
    s.number = static_cast<int>((*j)["number"].as_number());
    s.url = (*j)["html_url"].as_string();
    s.ok = true;
    for (const std::string& c : r.comments) { // (the logs; a failed one leaves the issue, said in the error)
        Json comment = Json::object();
        comment.set("body", c);
        const Http ca = request("POST", api() + "/repos/" + kRepository + "/issues/" +
                                              std::to_string(s.number) + "/comments",
                                  comment.dump(), "application/json", token);
        if (!ca.error.empty() || ca.status != 201) s.error = "the issue was opened, but a log couldn't be added: " + answer_error(ca, "GitHub");
    }
    return s;
}

Issue fetch_issue(int number, const std::string& token) {
    Issue issue;
    if (!can_log_in()) {
        issue.error = "GitHub reporting is disabled";
        return issue;
    }
    const std::string base = api() + "/repos/" + kRepository + "/issues/" + std::to_string(number);
    const Http a = request("GET", base, {}, {}, token);
    const auto j = Json::parse(a.text);
    if (!a.error.empty() || a.status != 200 || !j || !j->is_object()) {
        issue.error = answer_error(a, "GitHub");
        return issue;
    }
    issue.title = (*j)["title"].as_string();
    issue.state = (*j)["state"].as_string();
    const Http c = request("GET", base + "/comments?per_page=100", {}, {}, token);
    const auto list = Json::parse(c.text);
    if (!c.error.empty() || c.status != 200 || !list || !list->is_array()) {
        issue.error = answer_error(c, "GitHub");
        return issue;
    }
    for (const Json& comment : list->items()) {
        const std::string& body = comment["body"].as_string();
        // (the game's own: a log, the settings, as tools/player_report.hpp writes them)
        if (body.rfind("**", 0) == 0 && body.find("```text\n") != std::string::npos) {
            ++issue.logs;
            continue;
        }
        issue.answers.push_back({comment["user"]["login"].as_string(), body});
    }
    issue.ok = true;
    return issue;
}

Sent upload(const std::string&, const std::string&, const std::string&, const std::string&) {
    return {false, 0, {}, "automatic reports are disabled"};
}

void cancel_uploads() {}

static std::string support_origin() {
    if (const char* test = std::getenv("SPIKEOUT_TEST_SUPPORT_URL")) {
        const std::string origin = test;
        if (origin.starts_with("http://127.0.0.1:") &&
            origin.find_first_not_of("0123456789", 17) == std::string::npos) return origin;
    }
    const std::string origin = SPIKEOUT_SUPPORT_URL;
    return origin.starts_with("https://") ? origin : "";
}

bool support_available() { return !support_origin().empty(); }

Sent send_support(const std::string& body, const std::string& match, const std::string& id,
                  const std::string& recording, const std::string& range, bool final,
                  const std::string& version, const std::string& game) {
    const auto origin = support_origin();
    if (origin.empty()) return {false, 0, {}, "support reporting is disabled"};
    if (body.empty() || body.size() > kSupportZipLimit)
        return {false, 0, {}, "Report ZIP is empty or larger than 32 MB"};
    std::vector<std::string> headers{
        "X-Report-Case: " + match, "X-Report-Request: " + id, "X-Report-Recording: " + recording,
        "X-Report-Range: " + range, std::string("X-Report-Final: ") + (final ? "1" : "0"),
        "X-Report-Version: " + version};
    if (!game.empty() && game.find_first_not_of("0123456789abcdef/") == std::string::npos)
        headers.push_back("X-Report-Game: " + game);
    const Http answer = request("POST", origin + "/v1/reports", body, "application/zip", {}, headers);
    const auto result = Json::parse(answer.text);
    if (answer.error.empty() && (answer.status == 200 || answer.status == 201) && result &&
        (*result)["request"].as_string() == id && (*result)["number"].as_number() > 0)
        return {true, static_cast<int>((*result)["number"].as_number()), {}, {}};
    return {false, 0, {}, answer_error(answer, "DIY Game Lab support")};
}

std::optional<SupportReceipt> support_part(const std::string& match, const std::string& id,
    const std::string& recording, const std::string& range, bool final, const std::string& version,
    const std::string& game, const std::string& digest, uint64_t total, uint64_t offset, const std::string* body, const std::function<bool()>& idle) {
    const auto origin = support_origin();
    if (origin.empty() || !total || (body && (body->empty() || body->size() > kReportPartLimit))) return {};
    std::vector<std::string> headers{
        "X-Report-Case: " + match, "X-Report-Request: " + id, "X-Report-Recording: " + recording,
        "X-Report-Range: " + range, std::string("X-Report-Final: ") + (final ? "1" : "0"),
        "X-Report-Version: " + version, "X-Report-Hash: " + digest,
        "X-Report-Size: " + std::to_string(total), "X-Report-Offset: " + std::to_string(offset)};
    if (!game.empty()) headers.push_back("X-Report-Game: " + game);
    static const std::atomic<bool> permitted{true};
    const Cancellation cancel{{}, permitted, idle};
    const auto answer = request(body ? "POST" : "GET", origin + "/v3/reports/" + id,
        body ? *body : std::string{}, body ? "application/octet-stream" : "", {}, headers, idle ? &cancel : nullptr);
    const auto value = Json::parse(answer.text);
    if (!answer.error.empty() || (answer.status != 200 && answer.status != 201 && answer.status != 202) || !value ||
        (*value)["request"].as_string() != id || (*value)["digest"].as_string() != digest ||
        (*value)["size"].as_string() != std::to_string(total) ||
        (*value)["complete"].kind() != Json::Kind::Bool || (*value)["next"].kind() != Json::Kind::String) return {};
    uint64_t next=0;const auto& field=(*value)["next"].as_string();
    const auto parsed=std::from_chars(field.data(),field.data()+field.size(),next);
    if(parsed.ec!=std::errc{} || parsed.ptr!=field.data()+field.size() || field!=std::to_string(next) || next>total)return {};
    const double number=(*value)["number"].as_number(-1);
    const bool complete = (*value)["complete"].as_bool();
    if (complete && (next != total || number < 1 || number > 2147483647 || static_cast<int>(number) != number)) return {};
    return SupportReceipt{next, complete, complete ? static_cast<int>(number) : 0};
}

static std::optional<ReplayReceipt> training_receipt(const Http& answer, const std::string& id, uint64_t total, const std::string& digest) {
    const auto result = Json::parse(answer.text);
    if (!answer.error.empty() || (answer.status != 200 && answer.status != 201) || !result ||
        (*result)["id"].as_string() != id || (*result)["next"].kind() != Json::Kind::Number ||
        (*result)["complete"].kind() != Json::Kind::Bool) return std::nullopt;
    if ((*result)["digest"].as_string() != digest ||
        (*result)["size"].as_number(-1) != static_cast<double>(total)) return std::nullopt;
    const auto next = (*result)["next"].as_number();
    if (!(next >= 0 && next <= static_cast<double>(total))) return std::nullopt;
    const auto offset = static_cast<uint64_t>(next);
    if (static_cast<double>(offset) != next) return std::nullopt;
    const bool complete = offset == total;
    if ((*result)["complete"].as_bool() != complete) return std::nullopt;
    return ReplayReceipt{offset, complete, (*result)["identity"].as_bool()};
}

std::optional<ReplayReceipt> training_progress(const std::string& id, const std::string& digest, uint64_t total,
                                               std::stop_token stop, const std::atomic<bool>& enabled, const std::function<bool()>& idle) {
    const auto origin = support_origin();
    if (origin.empty()) return std::nullopt;
    const Cancellation cancel{stop, enabled, idle};
    return training_receipt(request("GET", origin + "/v1/training-replays/" + id, {}, {}, {}, {
        "X-Replay-Hash: " + digest, "X-Replay-Size: " + std::to_string(total)}, &cancel), id, total, digest);
}

std::optional<ReplayReceipt> send_training_part(const std::string& id, const std::string& digest,
                                               uint64_t total, uint64_t offset, const std::string& body,
                                               const std::string& token, const std::string& network_name,
                                               std::stop_token stop, const std::atomic<bool>& enabled, const std::function<bool()>& idle) {
    const auto origin = support_origin();
    if (origin.empty() || body.empty() || body.size() > kSupportZipLimit) return std::nullopt;
    const Cancellation cancel{stop, enabled, idle};
    std::vector<std::string> headers{
        "X-Replay-Hash: " + digest, "X-Replay-Size: " + std::to_string(total),
        "X-Replay-Offset: " + std::to_string(offset)};
    if (!network_name.empty() && network_name.size() <= 192 &&
        network_name.find_first_not_of("0123456789abcdef") == std::string::npos)
        headers.push_back("X-Replay-Network-Name: " + network_name);
    const auto bearer = origin.starts_with("https://") ? token : std::string{};
    return training_receipt(request("POST", origin + "/v1/training-replays/" + id,
                                    body, "application/octet-stream", bearer, headers, &cancel), id, total, digest);
}

} // namespace net::report
