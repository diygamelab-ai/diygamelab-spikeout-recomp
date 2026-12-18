// A bug report sent from the game to GitHub (the owner's design, 2026-11-09): an issue on the project's repository,
// the report's text in it and the game's logs in comments under it, opened by the player, logged in to GitHub from the
// game (GitHub's device flow: a code the player types on github.com/login/device; the project's GitHub App, its only
// permission "Issues: read and write", installed on the project's repository). Not logged in: a zip, attached by hand.
// Each call blocks (the window runs it on a thread of its own).
#pragma once

#include <functional>

#include <atomic>
#include <cstdint>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace net::report {

struct Report {
    std::string title, body;           // the issue (Markdown)
    std::vector<std::string> comments; // the logs, each a comment (GitHub takes 65,536 characters a comment)
};
constexpr std::size_t kCommentLimit = 60000; // (characters: under GitHub's 65,536, room for the fences)
constexpr std::size_t kComments = 4;         // (the logs, the run before, the crash report, the settings)

struct Sent {
    bool ok = false;
    int number = 0;    // the issue's
    std::string url;   // its page
    std::string error; // why not, in plain words
};

bool available(); // automatic reports have an explicit upload endpoint
bool can_log_in(); // a GitHub App's client ID built in

// GitHub's device flow: the code the player types on the page given, then asked for every `interval` seconds until
// they have said yes (or no), or it ran out.
struct DeviceCode {
    std::string device_code, user_code, verification_uri, error;
    int interval = 5, expires_in = 900;
};
DeviceCode login_start();
struct Poll {
    enum class State { pending, slow_down, done, denied, expired, failed } state = State::failed;
    std::string token, error;
};
Poll login_poll(const std::string& device_code);
std::string login_name(const std::string& token, std::string* error = nullptr); // the token's GitHub name ("": not valid)

// As the logged-in player, straight to GitHub.
Sent send_as_user(const Report& report, const std::string& token);

// A sent report as it is on GitHub now, for the game's own page of it: open or closed, and the answers (the game's
// own log comments left out: `logs` counts them).
struct Answer {
    std::string author, body;
};
struct Issue {
    bool ok = false;
    std::string title, state, error; // state: "open" or "closed"
    std::vector<Answer> answers;
    int logs = 0;
};
Issue fetch_issue(int number, const std::string& token);

// Sends diagnostics to the configured report endpoint when the player allows it.
Sent upload(const std::string& what, const std::string& body, const std::string& type, const std::string& version);
// Any upload going on stops at once (the window closing: it never waits for one), and none starts after.
void cancel_uploads();

inline constexpr std::size_t kSupportZipLimit = 32u * 1024 * 1024;
inline constexpr std::size_t kReportPartLimit = 8u * 1024 * 1024;
struct SupportReceipt {
    uint64_t next = 0;
    bool complete = false;
    int number = 0;
};
std::optional<SupportReceipt> support_part(const std::string& match, const std::string& request,
    const std::string& recording, const std::string& range, bool final, const std::string& version,
    const std::string& game, const std::string& digest, uint64_t total, uint64_t offset,
    const std::string* body = nullptr, const std::function<bool()>& idle = {});
bool support_available();
struct ReplayReceipt {
    uint64_t next = 0;
    bool complete = false;
    bool identity = false;
};
std::optional<ReplayReceipt> training_progress(const std::string& id, const std::string& digest, uint64_t total,
                                               std::stop_token stop, const std::atomic<bool>& enabled, const std::function<bool()>& idle = {});
std::optional<ReplayReceipt> send_training_part(const std::string& id, const std::string& digest,
                                               uint64_t total, uint64_t offset, const std::string& body,
                                               const std::string& token, const std::string& network_name,
                                               std::stop_token stop, const std::atomic<bool>& enabled, const std::function<bool()>& idle = {});
Sent send_support(const std::string& body, const std::string& match, const std::string& request,
                  const std::string& recording, const std::string& range, bool final,
                  const std::string& version, const std::string& game);

} // namespace net::report
