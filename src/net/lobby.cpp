#include "net/lobby.hpp"
#include "net/ca_file.hpp"

#include <chrono>
#include <algorithm>
#include <curl/curl.h>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <poll.h>
#endif

namespace net {

namespace {

constexpr auto kKeepAlive = std::chrono::seconds(30);
constexpr auto kRegistrationTimeout = std::chrono::seconds(15);

struct CurlGlobal {
    CurlGlobal() { curl_global_init(CURL_GLOBAL_DEFAULT); }
    ~CurlGlobal() { curl_global_cleanup(); }
};

// Until the socket has something to read, or `ms` milliseconds.
void wait_readable(curl_socket_t s, int ms) {
#ifdef _WIN32
    WSAPOLLFD p{s, POLLRDNORM, 0};
    WSAPoll(&p, 1, ms);
#else
    pollfd p{s, POLLIN, 0};
    ::poll(&p, 1, ms);
#endif
}

} // namespace

bool LobbyClient::available() { return true; }

LobbyClient::LobbyClient() { static CurlGlobal global; }

LobbyClient::~LobbyClient() {
    stop_ = true;
    changed_.notify_all();
    if (thread_.joinable()) thread_.join();
}

std::optional<std::string> LobbyClient::take_relisted_code() {
    if (!relisted_) return std::nullopt;
    std::lock_guard guard(lock_);
    relisted_ = false;
    return relisted_code_;
}

std::string LobbyClient::error() const {
    std::lock_guard guard(lock_);
    return error_;
}

void LobbyClient::connect(const std::string& build, const std::string& name, const std::string& url, const std::string& kind) {
    if (thread_.joinable()) return;
    Json hello = Json::object();
    hello.set("t", "hello"), hello.set("build", build), hello.set("name", name), hello.set("version", SPIKEOUT_VERSION);
    if (!kind.empty()) hello.set("kind", kind);
    network_play_ = kind.empty();
    hello_ = hello.dump();
    thread_ = std::thread([this, url, h = hello.dump()] { run(url, h); });
}

void LobbyClient::send(const Json& message) {
    std::lock_guard guard(lock_);
    const auto& type = message["t"].as_string();
    if (type == "hello") hello_ = message.dump();
    if (network_play_ && type == "host") {
        offer_ = message;
        room_state_ = Json::object();
        room_state_.set("t", "update");
        room_state_.set("taken", 1);
        room_state_.set("started", false);
    } else if (network_play_ && type == "update" && offer_["t"].as_string() == "host") {
        // Some callers send only watchers or started. Merge the known fields,
        // rather than replaying a backlog of obsolete updates on reconnection.
        for (const char* key : {"taken", "started", "watchers", "stage", "area", "difficulty"})
            if (message[key].kind() != Json::Kind::Null) room_state_.set(key, message[key]);
    } else if (type == "unhost") {
        recover_room_ = false;
        offer_ = Json{};
        room_state_ = Json{};
        relisted_ = false;
        changed_.notify_all();
    }
    if (failed_ || recovering_) return; // failed writes must not accumulate forever
    out_.push_back(message.dump());
}

std::optional<Json> LobbyClient::next(int ms) {
    std::unique_lock guard(lock_);
    // (ms 0: a look, no wait. A condition variable's wait_for of 0 ms still slept to Windows' next timer tick (~15 ms,
    // MinGW's winpthreads): the window's pass for an internet room's host asks every picture, and smooth motion's
    // pictures were held to ~64 a second on the owner's 100 Hz screen, 2026-11-28)
    if (ms > 0) changed_.wait_for(guard, std::chrono::milliseconds(ms), [&] { return !in_.empty() || failed_; });
    if (in_.empty()) return std::nullopt;
    Json m = std::move(in_.front());
    in_.pop_front();
    return m;
}

std::optional<Json> LobbyClient::wait_for(const std::string& t, int ms) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    std::unique_lock guard(lock_);
    for (;;) {
        for (auto it = in_.begin(); it != in_.end(); ++it)
            if ((*it)["t"].as_string() == t || (*it)["t"].as_string() == "error") {
                Json m = std::move(*it);
                in_.erase(it);
                return m;
            }
        if (failed_ || changed_.wait_until(guard, until) == std::cv_status::timeout) return std::nullopt;
    }
}

void LobbyClient::run(std::string url, std::string hello) {
    bool restore = false;
    auto delay = std::chrono::seconds(1);
    while (!stop_) {
        const bool registered = connection(url, hello, restore);
        std::unique_lock guard(lock_);
        if (stop_ || !recover_room_) break;
        recovering_ = true;
        if (registered) delay = std::chrono::seconds(1);
        std::printf("lobby: disconnected; retrying registration in %lld s\n", static_cast<long long>(delay.count()));
        changed_.wait_for(guard, delay, [&] { return stop_ || !recover_room_; });
        if (stop_ || !recover_room_) break;
        // No old welcomes, hosted replies, introductions or writes may cross
        // connections. The latest listing snapshot replaces queued updates.
        in_.clear();
        out_.clear();
        error_.clear();
        failed_ = false;
        hello = hello_;
        restore = true;
        delay = std::min(delay * 2, std::chrono::seconds(30));
    }
    recovering_ = false;
}

bool LobbyClient::connection(const std::string& url, const std::string& hello, bool restore) {
    bool registered = false;
    enum class Registration { normal, welcome, hosted };
    auto registration = restore ? Registration::welcome : Registration::normal;
    auto deadline = std::chrono::steady_clock::now() + kRegistrationTimeout;
    auto fail = [this](const std::string& why) {
        {
            std::lock_guard guard(lock_);
            error_ = why;
        }
        connected_ = false;
        failed_ = true;
        changed_.notify_all();
    };
    CURL* c = curl_easy_init();
    if (!c) { fail("can't start libcurl"); return false; }
    // Also used on early returns: a failed connection never retains its socket.
    struct Close {
        CURL* c;
        std::atomic<bool>& connected;
        ~Close() { curl_easy_cleanup(c); connected = false; }
    } close{c, connected_};
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_CONNECT_ONLY, 2L); // (a WebSocket, sent and received by hand)
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_REVOKE_BEST_EFFORT | CURLSSLOPT_NATIVE_CA));
    set_ca_file(c);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "spikeout-recomp");
    if (const CURLcode r = curl_easy_perform(c); r != CURLE_OK) {
        fail(std::string("the lobby: ") + curl_easy_strerror(r));
        return false;
    }
    curl_socket_t socket = CURL_SOCKET_BAD;
    curl_easy_getinfo(c, CURLINFO_ACTIVESOCKET, &socket);
    connected_ = true;
    {
        std::lock_guard guard(lock_);
        out_.push_front(hello);
    }
    auto last_sent = std::chrono::steady_clock::now();
    auto progress_at = last_sent;
    std::optional<std::chrono::steady_clock::time_point> pong_due;
    std::deque<std::string> sending;
    std::size_t offset = 0;
    std::string frame;
    std::vector<char> buffer(16384);
    while (!stop_) {
        if (registration != Registration::normal) {
            std::lock_guard guard(lock_);
            if (!recover_room_) return registered;
            if (std::chrono::steady_clock::now() >= deadline) {
                error_ = "the lobby didn't restore the room in time";
                connected_ = false;
                failed_ = true;
                changed_.notify_all();
                return registered;
            }
        }
        // Out: what's queued (and now and then a ping, answered by the lobby itself).
        {
            std::lock_guard guard(lock_);
            if (sending.empty() && !out_.empty()) progress_at = std::chrono::steady_clock::now();
            while (!out_.empty()) {
                sending.push_back(std::move(out_.front()));
                out_.pop_front();
            }
        }
        const auto now = std::chrono::steady_clock::now();
        if (pong_due && now >= *pong_due) {
            fail("the lobby didn't answer its keepalive");
            return registered;
        }
        if (sending.empty() && now - last_sent > kKeepAlive) {
            sending.push_back("ping");
            progress_at = now;
            pong_due = now + kRegistrationTimeout;
        }
        while (!sending.empty() && !stop_) {
            if (std::chrono::steady_clock::now() - progress_at > kRegistrationTimeout) {
                fail("the lobby stopped accepting writes");
                return registered;
            }
            const auto& m = sending.front();
            std::size_t sent = 0;
            const CURLcode r = curl_ws_send(c, m.data() + offset, m.size() - offset, &sent, 0, CURLWS_TEXT);
            if (r != CURLE_OK && r != CURLE_AGAIN) {
                fail(std::string("the lobby: ") + curl_easy_strerror(r));
                return registered;
            }
            offset += sent;
            if (sent) progress_at = last_sent = std::chrono::steady_clock::now();
            if (offset == m.size()) {
                sending.pop_front();
                offset = 0;
            } else break; // partial/AGAIN: preserve this frame; retry after poll
        }
        // In: whole text frames, as JSON.
        while (!stop_) {
            std::size_t got = 0;
            const struct curl_ws_frame* meta = nullptr;
            const CURLcode r = curl_ws_recv(c, buffer.data(), buffer.size(), &got, &meta);
            if (r == CURLE_AGAIN) break;
            if (r != CURLE_OK) {
                fail(std::string("the lobby: ") + curl_easy_strerror(r));
                return registered;
            }
            if (meta && (meta->flags & CURLWS_CLOSE)) {
                fail("the lobby closed the connection");
                return registered;
            }
            frame.append(buffer.data(), got);
            if (!meta || meta->bytesleft > 0 || (meta->flags & CURLWS_CONT)) continue;
            if (meta->flags & CURLWS_TEXT) {
                if (frame == "pong") {
                    pong_due.reset();
                } else if (auto j = Json::parse(frame)) {
                    std::lock_guard guard(lock_);
                    const auto& type = (*j)["t"].as_string();
                    if (registration == Registration::welcome && type == "welcome") {
                        Json offer = offer_;
                        if (!room_code_.empty()) offer.set("takeover", room_code_);
                        out_.push_back(offer.dump());
                        registration = Registration::hosted;
                        deadline = std::chrono::steady_clock::now() + kRegistrationTimeout;
                        frame.clear();
                        continue;
                    }
                    if (type == "hosted" && network_play_ && offer_["t"].as_string() == "host" &&
                        !(*j)["code"].as_string().empty()) {
                        room_code_ = (*j)["code"].as_string();
                        recover_room_ = registered = true;
                        if (registration == Registration::hosted) {
                            out_.push_back(room_state_.dump());
                            relisted_code_ = room_code_;
                            relisted_ = true;
                            recovering_ = false;
                            registration = Registration::normal;
                            std::printf("lobby: room registration restored\n");
                            frame.clear();
                            continue;
                        }
                    }
                    if (type == "error" && recover_room_) {
                        if (registration != Registration::normal) {
                            error_ = "the lobby refused room restoration: " + (*j)["why"].as_string();
                            connected_ = false;
                            failed_ = true;
                            changed_.notify_all();
                            return registered;
                        }
                        if ((*j)["why"].as_string() == "no game offered") {
                            // A live socket can lose its registration too. Keep
                            // the game, and re-offer on this same connection.
                            recovering_ = true;
                            Json offer = offer_;
                            if (!room_code_.empty()) offer.set("takeover", room_code_);
                            out_.clear();
                            out_.push_back(offer.dump());
                            registration = Registration::hosted;
                            deadline = std::chrono::steady_clock::now() + kRegistrationTimeout;
                            frame.clear();
                            continue;
                        }
                    }
                    in_.push_back(std::move(*j));
                    changed_.notify_all();
                }
            }
            frame.clear();
        }
        wait_readable(socket, 20);
    }
    std::size_t ignored = 0;
    curl_ws_send(c, "", 0, &ignored, 0, CURLWS_CLOSE);
    connected_ = false;
    return registered;
}

} // namespace net
