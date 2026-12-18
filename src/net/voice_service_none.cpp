#include "net/voice_service.hpp"

namespace net::voice_service {
std::string base_url() { return {}; }
Result live_request(const std::string&, const std::string&, const std::string&) {
    Result result;
    result.error = "Live service unavailable";
    return result;
}
Result player_request(const std::string&, const std::string&, const std::string&, const std::function<bool()>&) { return {.error = "Player service unavailable"}; }
Result login(const std::string&, const std::string&) { return {.error = "Voice service unavailable"}; }
Result game_login(const std::string&, const std::string&, const std::string&, const std::string&, const std::string&) { return {.error = "Voice service unavailable"}; }
Result game_start(const std::string&, const std::string&, const std::string&, const std::string&) { return {.error = "Voice service unavailable"}; }
Result presence(const std::string&) { return {.error = "Voice service unavailable"}; }
void closed(const std::string&) {}
Result voice_credentials(const std::string&) { return {.error = "Voice service unavailable"}; }
Result reset_voice(const std::string&) { return {.error = "Voice service unavailable"}; }
Result renew_room_grant(const std::string&, const std::string&) { return {.error = "Voice service unavailable"}; }
Result device_logout(const std::string&) { return {.error = "Voice service unavailable"}; }
void logout(const std::string&) {}
Result create_room(const std::string&, const std::string&, const std::string&, uint8_t, const std::string&) { return {.error = "Voice service unavailable"}; }
Result join_room(const std::string&, const std::string&, const std::string&, uint8_t) { return {.error = "Voice service unavailable"}; }
Result credentials(const std::string&, const std::string&) { return {.error = "Voice service unavailable"}; }
void end_room(const std::string&, const std::string&) {}
void leave_room(const std::string&, const std::string&) {}
} // namespace net::voice_service
