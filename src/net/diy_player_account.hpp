#pragma once

#include "net/json.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace net::diy_player_account {

inline constexpr std::string_view kOrigin = "https://spikeout-vos-server.diygamelab.com";

struct LiveResult { bool ok = false; std::string id; };
LiveResult live_request(const std::string& action, const std::string& value, const std::string& token);

class Client {
public:
    struct Snapshot {
        std::string username;
        std::string status;
        bool busy = false;
    };

    explicit Client(std::string version, std::string origin = std::string(kOrigin));
    Snapshot snapshot() const;
    void sign_in(std::string email, std::string password);
    void sign_out();
    void social(std::string action, Json body = Json::object());
    Json social_state() const;
    std::string social_status() const;
    std::string access_token() const;
    bool take_changed() { return changed_.exchange(false); }

private:
    const std::string version_;
    const std::string origin_;
    mutable std::mutex lock_;
    Snapshot state_;
    std::string device_token_, access_token_;
    Json social_ = Json::object();
    std::string social_status_;
    std::atomic<bool> changed_{false};
    std::jthread worker_;
};

} // namespace net::diy_player_account
