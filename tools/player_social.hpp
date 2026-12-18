#pragma once
#include "net/json.hpp"
#include "voice_account.hpp"
#include <deque>
#include <functional>
#include <algorithm>
namespace tools {
// Own worker: HTTP, refresh and friend mutations never run on the game/render
// thread.
class PlayerSocial {
public:
  std::atomic<bool> changed{false};
  explicit PlayerSocial(VoiceAccount &account, std::function<bool()> postgame_idle = {})
      : account_(account), postgame_idle_(std::move(postgame_idle)),
        worker_([this](std::stop_token stop) { run(stop); }) {}
  ~PlayerSocial() {
    worker_.request_stop();
    cv_.notify_all();
  }
  net::Json snapshot() const {
    std::lock_guard g(lock_);
    return state_;
  }
  std::string status() const {
    std::lock_guard g(lock_);
    return error_;
  }
  void command(std::string action, net::Json body = net::Json::object()) {
    std::lock_guard g(lock_);
    if (commands_.size() < 16)
      commands_.push_back({std::move(action), std::move(body)});
    cv_.notify_all();
  }
  net::Json damage_history() const {
    std::lock_guard g(lock_);
    return damage_history_;
  }
  std::string damage_history_error() const {
    std::lock_guard g(lock_);
    return damage_history_error_;
  }
  void request_damage_history() {
    std::lock_guard g(lock_);
    damage_history_ = {};
    damage_history_error_.clear();
    history_wanted_ = true;
    cv_.notify_all();
  }
  void set_match_active(bool active) {
    match_active_.store(active);
    cv_.notify_all();
  }
  void finish_match(uint64_t session, int seat, const std::array<std::string, 4>& tickets) {
    if (!session || seat < 0 || seat >= 4 || tickets[seat].empty()) return;
    const auto token = account_.access_token();
    if (token.empty()) return;
    std::lock_guard g(lock_);
    if (completed_.size() < 16)
      completed_.push_back({session, seat, tickets, token});
    cv_.notify_all();
  }
  void wait_for_completed_rooms(std::chrono::steady_clock::time_point deadline) {
    std::unique_lock g(lock_);
    cv_.wait_until(g, deadline, [&] { return completed_.empty(); });
  }
  void context(uint64_t session, int seat,
               const std::array<std::string, 4> &tickets) {
    std::lock_guard g(lock_);
    if (session_ == session && seat_ == seat && tickets_ == tickets) return;
    if (session_ != session || seat_ != seat) {
      session_ = session;
      seat_ = seat;
      ticket_.clear();
      names_.fill({});
      mint_ = true;
    }
    for (std::size_t s = 0; s < tickets.size(); ++s)
      if (tickets_[s] != tickets[s]) names_[s].clear();
    tickets_ = tickets;
    resolve_ = true;
    cv_.notify_all();
  }
  std::string ticket() const {
    std::lock_guard g(lock_);
    return ticket_;
  }
  std::string name(int seat) const {
    std::lock_guard g(lock_);
    return seat >= 0 && seat < 4 ? names_[seat] : std::string();
  }

private:
  VoiceAccount &account_;
  std::function<bool()> postgame_idle_;
  mutable std::mutex lock_;
  std::condition_variable cv_;
  net::Json state_ = net::Json::object();
  std::string error_, token_, ticket_;
  uint64_t session_ = 0;
  int seat_ = -1;
  bool mint_ = true, resolve_ = true;
  std::atomic<bool> match_active_{false};
  struct Room {
    uint64_t session;
    int seat;
    std::array<std::string, 4> tickets;
    std::string token;
  };
  std::deque<Room> completed_;
  std::array<std::string, 4> tickets_{}, names_{};
  std::deque<std::pair<std::string, net::Json>> commands_;
  net::Json damage_history_;
  std::string damage_history_error_;
  bool history_wanted_ = false;
  std::jthread worker_;
  static std::string hex(uint64_t s) {
    char out[17];
    std::snprintf(out, sizeof out, "%016llx",
                  static_cast<unsigned long long>(s));
    return out;
  }
  static net::Json resolve_body(uint64_t session, int seat, const std::array<std::string, 4>& tickets, bool played) {
    auto body = net::Json::object(), list = net::Json::array();
    body.set("gameSession", hex(session));
    body.set("viewerSeat", seat);
    body.set("played", played);
    for (int s = 0; s < 4; ++s) {
      if (tickets[s].empty()) continue;
      auto item = net::Json::object();
      item.set("seat", s);
      item.set("ticket", tickets[s]);
      list.push(std::move(item));
    }
    body.set("tickets", list);
    return body;
  }
  void run(std::stop_token stop) {
    using Clock = std::chrono::steady_clock;
    const auto idle = [&] { return !match_active_.load() && !stop.stop_requested(); };
    const auto can_finish = [&] { return idle() && (!postgame_idle_ || postgame_idle_()); };
    auto mint_at = Clock::time_point{};
    while (!stop.stop_requested()) {
      const auto token = account_.access_token();
      std::unique_lock g(lock_);
      const auto now = Clock::now();
      if (token_ != token) {
        token_ = token;
        state_ = net::Json::object();
        names_.fill({});
        ticket_.clear();
        commands_.clear();
        std::erase_if(completed_, [&](const Room& room) { return room.token != token; });
        damage_history_ = {};
        damage_history_error_.clear();
        error_.clear();
        mint_ = resolve_ = true;
        changed = true;
      }
      const auto session = session_;
      const int seat = seat_;
      const auto tickets = tickets_;
      std::string action;
      auto body = net::Json::object();
      bool automatic = false, postgame = false;
      if (!token.empty() && !commands_.empty()) {
        action = commands_.front().first;
        body = commands_.front().second;
        commands_.pop_front();
      } else if (!token.empty() && std::exchange(history_wanted_, false)) {
        action = "friendly-fire-history";
      } else if (can_finish() && !completed_.empty()) {
        const auto& room = completed_.front();
        action = "resolve";
        body = resolve_body(room.session, room.seat, room.tickets, true);
        automatic = postgame = true;
      } else if (idle() && !token.empty() && session && seat >= 0 && seat < 4 &&
                 (mint_ || now >= mint_at)) {
        action = "ticket";
        body.set("gameSession", hex(session));
        body.set("seat", seat);
        mint_ = false;
        mint_at = now + std::chrono::hours(7);
        automatic = true;
      } else if (idle() && session && resolve_ &&
                 std::any_of(tickets.begin(), tickets.end(), [](const auto& ticket) { return !ticket.empty(); })) {
        action = "resolve";
        body = resolve_body(session, seat, tickets, false);
        resolve_ = false;
        automatic = true;
      } else {
        cv_.wait_for(g, std::chrono::milliseconds(500));
        continue;
      }
      g.unlock();
      std::function<bool()> permitted;
      if (postgame) permitted = can_finish;
      else if (automatic) permitted = idle;
      const auto result = net::voice_service::player_request(action, body.dump(), token, permitted);
      g.lock();
      if (postgame) {
        if (can_finish()) completed_.pop_front();
        cv_.notify_all();
        continue; // A completed game's response must not change the room's names.
      }
      if (action == "friendly-fire-history") {
        if (account_.access_token() == token) {
          damage_history_ = net::Json::parse(result.social_json).value_or(net::Json());
          damage_history_error_ = result.ok() ? "" : result.error;
          changed = true;
        }
        continue;
      }
      if (account_.access_token() != token || session_ != session || seat_ != seat ||
          (action == "resolve" && tickets_ != tickets))
        continue;
      if (automatic && !idle()) {
        if (action == "ticket") mint_ = true;
        else resolve_ = true;
        continue;
      }
      if (!result.ok()) {
        error_ = result.error;
        if (action == "ticket") mint_at = Clock::now() + std::chrono::seconds(60);
        changed = true;
        continue;
      }
      error_.clear();
      const auto json = net::Json::parse(result.social_json);
      if (!json) continue;
      if (action == "ticket") {
        ticket_ = (*json)["ticket"].as_string();
      } else if (action == "resolve") {
        names_.fill({});
        for (const auto &n : (*json)["names"].items()) {
          const int s = static_cast<int>(n["seat"].as_number(-1));
          if (s >= 0 && s < 4) names_[s] = n["username"].as_string();
        }
      } else {
        state_ = *json;
        if (action != "state" && idle()) {
          names_.fill({});
          resolve_ = true;
        }
      }
      changed = true;
    }
  }
}; // PlayerSocial
} // namespace tools
