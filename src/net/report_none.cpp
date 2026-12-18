// Built without online reporting: a report can only be saved as a zip (src/net/report.hpp).
#include "net/report.hpp"

namespace net::report {

bool available() { return false; }
bool can_log_in() { return false; }
DeviceCode login_start() { return {{}, {}, {}, "online reporting is disabled"}; }
Poll login_poll(const std::string&) { return {}; }
std::string login_name(const std::string&, std::string* error) {
    if (error) *error = "online reporting is disabled";
    return {};
}
Sent send_as_user(const Report&, const std::string&) { return {false, 0, {}, "online reporting is disabled"}; }
Issue fetch_issue(int, const std::string&) {
    Issue i;
    i.error = "online reporting is disabled";
    return i;
}
Sent upload(const std::string&, const std::string&, const std::string&, const std::string&) {
    return {false, 0, {}, "online reporting is disabled"};
}
void cancel_uploads() {}
bool support_available() { return false; }
Sent send_support(const std::string&, const std::string&, const std::string&, const std::string&,
                  const std::string&, bool, const std::string&, const std::string&) {
    return {false, 0, {}, "support reporting is disabled"};
}

std::optional<SupportReceipt> support_part(const std::string&, const std::string&, const std::string&,
    const std::string&, bool, const std::string&, const std::string&, const std::string&, uint64_t,
    uint64_t, const std::string*, const std::function<bool()>&) { return {}; }

std::optional<ReplayReceipt> training_progress(const std::string&, const std::string&, uint64_t,
                                               std::stop_token, const std::atomic<bool>&, const std::function<bool()>&) { return std::nullopt; }

std::optional<ReplayReceipt> send_training_part(const std::string&, const std::string&,
                                               uint64_t, uint64_t, const std::string&, const std::string&, const std::string&,
                                               std::stop_token, const std::atomic<bool>&, const std::function<bool()>&) { return std::nullopt; }

} // namespace net::report
