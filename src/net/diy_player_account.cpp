#include "net/diy_player_account.hpp"

#include "net/ca_file.hpp"
#include "net/json.hpp"
#include "net/random_bytes.hpp"

#include <curl/curl.h>

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <utility>

namespace net::diy_player_account {
namespace {

struct Response {
    long status = 0;
    std::optional<Json> json;
};

Response request(const std::string& endpoint, std::string payload, const std::string& token,
                 const std::stop_token& stop) {
    if (stop.stop_requested()) return {};
    static const bool ready = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
    if (!ready) return {};
    const std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
    if (!curl) return {};
    const auto make_headers = [&] {
        auto* headers = curl_slist_append(nullptr, "Content-Type: application/json");
        if (!headers || token.empty()) return headers;
        if (auto* with_token = curl_slist_append(headers, ("Authorization: Bearer " + token).c_str())) return with_token;
        curl_slist_free_all(headers);
        return static_cast<curl_slist*>(nullptr);
    };
    const std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(make_headers(), curl_slist_free_all);
    if (!headers) return {};
    std::string response;
    curl_easy_setopt(curl.get(), CURLOPT_URL, endpoint.c_str());
    curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, headers.get());
    curl_easy_setopt(curl.get(), CURLOPT_USERAGENT, "diygamelab-spikeout-account");
    curl_easy_setopt(curl.get(), CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(curl.get(), CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_REVOKE_BEST_EFFORT | CURLSSLOPT_NATIVE_CA));
    curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, payload.data());
    curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(payload.size()));
    curl_easy_setopt(curl.get(), CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl.get(), CURLOPT_XFERINFODATA, &stop);
    curl_easy_setopt(curl.get(), CURLOPT_XFERINFOFUNCTION,
        +[](void* data, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
            return static_cast<const std::stop_token*>(data)->stop_requested() ? 1 : 0;
        });
    curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION,
        +[](char* data, std::size_t size, std::size_t count, void* opaque) -> std::size_t {
            auto& out = *static_cast<std::string*>(opaque);
            const auto length = size * count;
            if (length > 128 * 1024 - out.size()) return 0;
            out.append(data, length);
            return length;
        });
    curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
    set_ca_file(curl.get());
    const auto result = curl_easy_perform(curl.get());
    std::fill(payload.begin(), payload.end(), '\0');
    if (result != CURLE_OK) return {};
    Response answer;
    curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &answer.status);
    answer.json = Json::parse(response);
    return answer;
}

constexpr const char* platform() {
#ifdef _WIN32
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#else
    return "linux";
#endif
}

std::string launch_id() {
    std::array<uint8_t, 24> random{};
    if (!net::random_bytes(random.data(), random.size())) return {};
    std::string id;
    for (const auto byte : random) {
        id += "0123456789abcdef"[byte >> 4];
        id += "0123456789abcdef"[byte & 15];
    }
    return id;
}

bool valid_device_token(const std::string& token) {
    return token.size() == 45 && token.starts_with("d_") &&
        token.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == std::string::npos;
}

} // namespace

LiveResult live_request(const std::string& action, const std::string& value, const std::string& token) {
    if (token.empty() || (action != "reserve" && action != "start" && action != "heartbeat" &&
                          action != "stop" && action != "cancel")) return {};
    auto body = Json::object();
    body.set(action == "reserve" ? "watchUrl" : "id", value);
    const auto response = request(std::string(kOrigin) + "/v1/live/" + action, body.dump(), token, {});
    if (response.status < 200 || response.status >= 300) return {};
    std::string id;
    if (action == "reserve") {
        if (!response.json) return {};
        id = (*response.json)["id"].as_string();
        if (id.empty()) return {};
    }
    return {true, std::move(id)};
}

Client::Client(std::string version, std::string origin)
    : version_(std::move(version)), origin_(std::move(origin)) {
    state_.status = "Signed out";
}

Client::Snapshot Client::snapshot() const {
    std::lock_guard guard(lock_);
    return state_;
}

void Client::sign_in(std::string email, std::string password) {
    {
        std::lock_guard guard(lock_);
        if (state_.busy || !state_.username.empty()) return;
        if (email.empty() || password.empty()) {
            state_.status = "Enter your email and password.";
            changed_ = true;
            return;
        }
        state_.busy = true;
        state_.status = "Signing in…";
        changed_ = true;
    }
    worker_ = std::jthread([this, email = std::move(email), password = std::move(password)](std::stop_token stop) mutable {
        const auto launch = launch_id();
        auto body = Json::object();
        body.set("email", email);
        body.set("password", password);
        body.set("launchId", launch);
        body.set("version", version_);
        body.set("platform", platform());
        body.set("voiceProtocol", 2);
        auto payload = body.dump();
        body.set("password", "");
        std::fill(password.begin(), password.end(), '\0');
        const auto result = launch.empty() ? Response{} : request(origin_ + "/v1/game/login", std::move(payload), {}, stop);

        std::lock_guard guard(lock_);
        const auto login = result.status == 200 && result.json && result.json->is_object();
        if (login) {
            const auto& data = *result.json;
            const auto& device = data["deviceToken"].as_string();
            const auto& username = data["member"]["username"].as_string();
            if (valid_device_token(device) && !username.empty() && username.size() <= 32 &&
                !data["token"].as_string().empty() && data["voiceProtocol"].as_number() == 2) {
                device_token_ = device;
                access_token_ = data["token"].as_string();
                state_.username = username;
            }
        }
        state_.status = state_.username.empty() ? "Could not sign in. Check your credentials and email verification."
                                                : "Signed in";
        state_.busy = false;
        changed_ = true;
    });
}

void Client::sign_out() {
    std::string device;
    {
        std::lock_guard guard(lock_);
        if (state_.busy || device_token_.empty()) return;
        device = device_token_;
        state_.busy = true;
        state_.status = "Signing out…";
        changed_ = true;
    }
    worker_ = std::jthread([this, device = std::move(device)](std::stop_token stop) {
        const auto response = request(origin_ + "/v1/game/logout", "{}", device, stop);
        std::lock_guard guard(lock_);
        if ((response.status >= 200 && response.status < 300) || response.status == 401) {
            device_token_.clear();
            access_token_.clear();
            social_ = Json::object();
            social_status_.clear();
            state_.username.clear();
            state_.status = "Signed out";
        } else {
            state_.status = "Could not sign out. Try again.";
        }
        state_.busy = false;
        changed_ = true;
    });
}

std::string Client::access_token() const {
    std::lock_guard guard(lock_);
    return access_token_;
}

Json Client::social_state() const {
    std::lock_guard guard(lock_);
    return social_;
}

std::string Client::social_status() const {
    std::lock_guard guard(lock_);
    return social_status_;
}

void Client::social(std::string action, Json body) {
    if (action != "state" && action != "profile" && action != "friends") return;
    std::string token;
    {
        std::lock_guard guard(lock_);
        if (state_.busy || access_token_.empty()) return;
        token = access_token_;
        state_.busy = true;
        social_status_ = "Updating friends…";
        changed_ = true;
    }
    worker_ = std::jthread([this, action = std::move(action), body = std::move(body),
                            token = std::move(token)](std::stop_token stop) {
        auto result = request(origin_ + "/v1/social/" + action, body.dump(), token, stop);
        std::lock_guard guard(lock_);
        if (result.status == 200 && result.json && result.json->is_object()) {
            social_ = std::move(*result.json);
            social_status_.clear();
        } else {
            social_status_ = "Could not update friends.";
        }
        state_.busy = false;
        changed_ = true;
    });
}

} // namespace net::diy_player_account
