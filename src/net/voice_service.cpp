#include "net/voice_service.hpp"

#include "net/ca_file.hpp"
#include "net/json.hpp"

#include <curl/curl.h>

#include <cstdlib>
#include <optional>

namespace net::voice_service {
namespace {

std::size_t keep(char* data, std::size_t size, std::size_t n, void* user) {
    auto& out = *static_cast<std::string*>(user);
    if (out.size() + size * n > 131072) return 0;
    out.append(data, size * n);
    return size * n;
}

std::optional<Json> request(const std::string& path, const Json& body, const std::string& token, std::string& error,
                            long* http_status = nullptr, const std::function<bool()>& idle = {}) {
    if (idle && !idle()) return std::nullopt;
#ifdef SPIKEOUT_VOICE_SERVICE_TESTING
    // Only the standalone test executable contains this loopback transport hook.
    const char* edge_base = std::getenv("SPIKEOUT_TEST_VOICE_EDGE_URL");
    const char* test_base = path == "/v2/voice/credentials" && edge_base ? edge_base : std::getenv("SPIKEOUT_TEST_VOICE_SERVICE_URL");
    const std::string base = test_base ? test_base : "";
    if (base.rfind("http://127.0.0.1:", 0) != 0) { error = "Invalid test service"; return std::nullopt; }
#else
    const std::string base = path == "/v2/voice/credentials" ? "https://spikeout-voice-control.diygamelab.workers.dev" : base_url();
#endif
    if (base.empty()) { error = "Voice service not configured"; return std::nullopt; }
    static const bool curl_ready = curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
    if (!curl_ready) { error = "Network unavailable"; return std::nullopt; }
    CURL* c = curl_easy_init();
    if (!c) { error = "Network unavailable"; return std::nullopt; }
    std::string text;
    long status = 0;
    const std::string payload = body.dump();
    curl_slist* headers = curl_slist_append(nullptr, "Content-Type: application/json");
    if (!token.empty()) headers = curl_slist_append(headers, ("Authorization: Bearer " + token).c_str());
    const std::string url = base + path;
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(c, CURLOPT_POST, 1L);
    curl_easy_setopt(c, CURLOPT_POSTFIELDS, payload.c_str());
    curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, static_cast<long>(payload.size()));
    curl_easy_setopt(c, CURLOPT_USERAGENT, "diygamelab-spikeout-voice");
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(c, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_REVOKE_BEST_EFFORT | CURLSSLOPT_NATIVE_CA));
    set_ca_file(c);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, keep);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &text);
    if (idle) {
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(c, CURLOPT_XFERINFODATA, &idle);
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, +[](void* data, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
            return (*static_cast<const std::function<bool()>*>(data))() ? 0 : 1;
        });
    }
    const CURLcode result = curl_easy_perform(c);
    if (result == CURLE_OK) curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    if (http_status) *http_status = status;
    curl_slist_free_all(headers);
    curl_easy_cleanup(c);
    if (result != CURLE_OK) { error = "Voice service connection failed"; return std::nullopt; }
    const auto json = Json::parse(text);
    if (!json || !json->is_object()) { error = "Invalid voice service response"; return std::nullopt; }
    if (status < 200 || status >= 300) {
        error = (*json)["error"].as_string();
        if (path == "/v2/voice/credentials" && status == 404) error = "Voice Worker update required (404)";
        if (error.empty()) error = "Voice service answered " + std::to_string(status);
        return std::nullopt;
    }
    return json;
}

Result room(const char* path, const std::string& token, const std::string& game_session,
            const std::string& secret_or_code, uint8_t seat) {
    Result result;
    Json body = Json::object();
    body.set("gameSession", game_session);
    body.set("seat", static_cast<int>(seat));
    body.set(std::string(path) == "/v1/rooms/join" ? "secret" : "gameCode", secret_or_code);
    const auto response = request(path, body, token, result.error);
    if (response) {
        result.room_id = (*response)["roomId"].as_string();
        result.secret = (*response)["secret"].as_string();
        result.room_grant = (*response)["roomGrant"].as_string();
        if (result.room_id.empty()) result.error = "Invalid room response";
    }
    return result;
}

} // namespace

std::string base_url() {
    return "https://spikeout-vos-server.diygamelab.com";
}

Result live_request(const std::string& action, const std::string& value, const std::string& token) {
    Result result;
    auto body = Json::object();
    body.set(action == "reserve" ? "watchUrl" : "id", value);
    const auto response = request("/v1/live/" + action, body, token, result.error, &result.http_status);
    if (response && action == "reserve") {
        result.room_id = (*response)["id"].as_string();
        if (result.room_id.empty()) result.error = "Invalid live registration";
    }
    return result;
}

Result player_request(const std::string& action, const std::string& body, const std::string& token,
                      const std::function<bool()>& idle) {
    Result r;
    if (action != "state" && action != "profile" && action != "friends" && action != "ticket" && action != "resolve" &&
        action != "friendly-fire-history" && action != "friendly-fire-sync") { r.error = "Invalid player action"; return r; }
    const auto input = Json::parse(body);
    if (!input || !input->is_object()) { r.error = "Invalid player request"; return r; }
    const auto response = request("/v1/social/" + action, *input, token, r.error, &r.http_status, idle);
    if (response) r.social_json = response->dump();
    return r;
}

Result login(const std::string& username, const std::string& password) {
    Result result;
    Json body = Json::object();
    body.set("email", username);
    body.set("password", password);
    const auto response = request("/v1/login", body, {}, result.error);
    if (response) {
        result.token = (*response)["token"].as_string();
        result.username = (*response)["member"]["username"].as_string();
        if (result.token.empty() || result.username.empty()) result.error = "Invalid login response";
    }
    return result;
}

void logout(const std::string& token) {
    if (token.empty()) return;
    std::string ignored;
    request("/v1/logout", Json::object(), token, ignored);
}

Result create_room(const std::string& token, const std::string& game_session, const std::string& code, uint8_t seat, const std::string& previous_secret) {
    if (previous_secret.empty()) return room("/v1/rooms", token, game_session, code, seat);
    Json body = Json::object();
    body.set("gameSession", game_session); body.set("gameCode", code); body.set("seat", static_cast<int>(seat));
    body.set("previousSecret", previous_secret);
    Result result;
    const auto response = request("/v1/rooms", body, token, result.error);
    if (response) {
        result.room_id = (*response)["roomId"].as_string(); result.secret = (*response)["secret"].as_string();
        result.room_grant = (*response)["roomGrant"].as_string();
        if (result.room_id.empty()) result.error = "Invalid room response";
    }
    return result;
}

Result join_room(const std::string& token, const std::string& game_session, const std::string& secret, uint8_t seat) {
    return room("/v1/rooms/join", token, game_session, secret, seat);
}

namespace {
void read_ice(const Json& response, Result& result) {
    result.room_id = response["roomId"].as_string();
    result.credential_id = response["credentialId"].as_string();
    result.voice_error = response["voiceError"].as_string();
    result.room_grant = response["roomGrant"].as_string();
    result.refresh_room_grant = response["roomGrantRefresh"].as_bool();
    result.expires_at_ms = static_cast<uint64_t>(response["expiresAt"].as_number());
    for (const auto& server : response["iceServers"].items()) {
        const std::string username = server["username"].as_string();
        const std::string password = server["credential"].as_string();
        if (username.empty() || password.empty()) continue;
        for (const auto& item : server["urls"].items()) {
            const std::string& url = item.as_string();
            if (url.rfind("turn:", 0) != 0 || url.find("?transport=udp") == std::string::npos) continue;
            const std::string host_port = url.substr(5, url.find('?') - 5);
            const auto colon = host_port.rfind(':');
            if (colon == std::string::npos) continue;
            const std::string port_text = host_port.substr(colon + 1);
            if (port_text != "3478" && port_text != "443") continue;
            const auto ip = resolve(host_port.substr(0, colon));
            if (!ip) continue;
            result.turn_servers.push_back({*ip, static_cast<uint16_t>(std::stoi(port_text))});
            result.turn_username = username;
            result.turn_password = password;
        }
    }

}
Result game_response(const std::string& path, const Json& body, const std::string& token = {}) {
    Result result;
    const auto response = request(path, body, token, result.error, &result.http_status);
    if (response) {
        result.token = (*response)["token"].as_string();
        result.device_token = (*response)["deviceToken"].as_string();
        result.username = (*response)["member"]["username"].as_string();
        read_ice(*response, result);
        if ((path == "/v1/game/start" || path == "/v1/game/login") && (result.token.empty() || result.username.empty()))
            result.error = "Invalid login response";
        else if ((path == "/v1/game/start" || path == "/v1/game/login") && (*response)["voiceProtocol"].as_number() != 2)
            result.error = "Update the voice backend for independent voice access";
    }
    return result;
}
Json launch_body(const std::string& launch_id, const std::string& version, const std::string& platform) {
    Json body = Json::object();
    body.set("launchId", launch_id); body.set("version", version); body.set("platform", platform);
    body.set("voiceProtocol", 2);
    return body;
}
} // namespace

Result game_login(const std::string& username, const std::string& password, const std::string& launch_id,
                  const std::string& version, const std::string& platform) {
    auto body = launch_body(launch_id, version, platform);
    body.set("email", username); body.set("password", password);
    auto result = game_response("/v1/game/login", body);
    if (result.ok() && (result.device_token.size() != 45 || !result.device_token.starts_with("d_")))
        result.error = "Invalid saved login response";
    return result;
}
Result game_start(const std::string& device_token, const std::string& launch_id,
                  const std::string& version, const std::string& platform) {
    return game_response("/v1/game/start", launch_body(launch_id, version, platform), device_token);
}
Result presence(const std::string& token) {
    return game_response("/v1/game/presence", Json::object(), token);
}
void closed(const std::string& token) {
    std::string ignored;
    request("/v1/game/closed", Json::object(), token, ignored);
}
Result voice_credentials(const std::string& room_grant) {
    Json body = Json::object(); body.set("roomGrant", room_grant);
    auto result = game_response("/v2/voice/credentials", body);
    if (result.ok() && (result.turn_servers.empty() || result.credential_id.empty() || !result.expires_at_ms))
        result.error = "Invalid voice credential response";
    return result;
}
Result reset_voice(const std::string& token) {
    return game_response("/v1/game/reset-voice", Json::object(), token);
}
Result renew_room_grant(const std::string& token, const std::string& room_id) {
    return game_response("/v1/rooms/" + room_id + "/grant", Json::object(), token);
}
Result device_logout(const std::string& device_token) {
    return game_response("/v1/game/logout", Json::object(), device_token);
}
Result credentials(const std::string& token, const std::string& room_id) {
    auto result = game_response("/v1/rooms/" + room_id + "/credentials", Json::object(), token);
    if (result.ok() && result.turn_servers.empty()) result.error = "No UDP TURN address available";
    return result;
}

void end_room(const std::string& token, const std::string& room_id) {
    std::string ignored;
    request("/v1/rooms/" + room_id + "/end", Json::object(), token, ignored);
}

void leave_room(const std::string& token, const std::string& room_id) {
    std::string ignored;
    request("/v1/rooms/" + room_id + "/leave", Json::object(), token, ignored);
}

} // namespace net::voice_service
