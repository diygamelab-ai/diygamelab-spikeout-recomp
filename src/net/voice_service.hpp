#pragma once

#include <functional>

#include "net/udp.hpp"

#include <string>
#include <vector>

namespace net::voice_service {

struct Result {
    std::string token, username, room_id, secret, error, social_json;
    std::string device_token, voice_error, credential_id, room_grant;
    bool refresh_room_grant = false;
    uint64_t expires_at_ms = 0;
    long http_status = 0;
    std::vector<Address> turn_servers;
    std::string turn_username, turn_password;
    bool ok() const { return error.empty(); }
};

// Fixed DIY Game Lab coordinator. Release builds do not accept runtime overrides.
std::string base_url();
Result live_request(const std::string& action, const std::string& value, const std::string& token);
Result player_request(const std::string& action, const std::string& body, const std::string& token,
                      const std::function<bool()>& idle = {});
Result login(const std::string& username, const std::string& password);
Result game_login(const std::string& username, const std::string& password, const std::string& launch_id,
                  const std::string& version, const std::string& platform);
Result game_start(const std::string& device_token, const std::string& launch_id,
                  const std::string& version, const std::string& platform);
Result presence(const std::string& token);
void closed(const std::string& token);
Result voice_credentials(const std::string& room_grant);
Result reset_voice(const std::string& token);
Result renew_room_grant(const std::string& token, const std::string& room_id);
Result device_logout(const std::string& device_token);
void logout(const std::string& token);
Result create_room(const std::string& token, const std::string& game_session, const std::string& code, uint8_t seat, const std::string& previous_secret = {});
Result join_room(const std::string& token, const std::string& game_session, const std::string& secret, uint8_t seat);
Result credentials(const std::string& token, const std::string& room_id);
void end_room(const std::string& token, const std::string& room_id);
void leave_room(const std::string& token, const std::string& room_id);

} // namespace net::voice_service
