#pragma once
#include "net/json.hpp"
#include "voice_account.hpp"
#include <deque>
#include <functional>
namespace tools {
// Own worker: HTTP, refresh and friend mutations never run on the game/render
// thread.
class PlayerSocial {
public:
  std::atomic<bool> changed{false};
  explicit PlayerSocial(VoiceAccount &account)
      : account_(account),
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
  void context(uint64_t session, int seat,
               const std::array<std::string, 4> &tickets,
               bool playing = false) {
    std::lock_guard g(lock_);
    if (session_ != session || seat_ != seat) {
      session_ = session;
      seat_ = seat;
      ticket_.clear();
      names_.fill({});
      mint_ = true;
      resolve_ = true;
    }
    if (tickets_ != tickets) {
      tickets_ = tickets;
      names_.fill({});
      resolve_ = true;
    }
    if (playing_ != playing) {
      playing_ = playing;
      resolve_ = true;
    }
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
  mutable std::mutex lock_;
  std::condition_variable cv_;
  net::Json state_ = net::Json::object();
  std::string error_, token_, ticket_;
  uint64_t session_ = 0;
  int seat_ = -1;
  bool mint_ = true, resolve_ = true, playing_ = false;
  std::array<std::string, 4> tickets_{}, names_{};
  std::deque<std::pair<std::string, net::Json>> commands_;
  std::jthread worker_;
  static std::string hex(uint64_t s) {
    char out[17];
    std::snprintf(out, sizeof out, "%016llx",
                  static_cast<unsigned long long>(s));
    return out;
  }
  void run(std::stop_token stop) {
    using Clock = std::chrono::steady_clock;
    auto refresh = Clock::time_point{}, resolve_at = Clock::time_point{},
         mint_at = Clock::time_point{};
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
        error_.clear();
        refresh = {};
        mint_ = resolve_ = true;
        changed = true;
      }
      if (token.empty() && !session_) {
        cv_.wait_for(g, std::chrono::milliseconds(500));
        continue;
      }
      const auto session = session_;
      const int seat = seat_;
      std::string action;
      auto body = net::Json::object();
      if (!token.empty() && !commands_.empty()) {
        action = commands_.front().first;
        body = commands_.front().second;
        commands_.pop_front();
      } else if (!token.empty() && now >= refresh) {
        action = "state";
        refresh = now + std::chrono::minutes(5);
      } else if (!token.empty() && session && seat >= 0 && seat < 4 &&
                 (mint_ || now >= mint_at)) {
        action = "ticket";
        body.set("gameSession", hex(session));
        body.set("seat", seat);
        mint_ = false;
        mint_at = now + std::chrono::hours(7);
      } else if (session && (resolve_ || now >= resolve_at)) {
        action = "resolve";
        body.set("gameSession", hex(session));
        body.set("viewerSeat", seat);
        body.set("played", playing_);
        auto list = net::Json::array();
        for (int s = 0; s < 4; ++s)
          if (!tickets_[s].empty()) {
            auto v = net::Json::object();
            v.set("seat", s);
            v.set("ticket", tickets_[s]);
            list.push(v);
          }
        body.set("tickets", list);
        resolve_ = false;
        resolve_at = now + std::chrono::seconds(60);
      } else {
        cv_.wait_for(g, std::chrono::milliseconds(500));
        continue;
      }
      g.unlock();
      const auto result =
          net::voice_service::player_request(action, body.dump(), token);
      g.lock();
      if (account_.access_token() != token || token_ != token ||
          session_ != session || seat_ != seat)
        continue;
      if (!result.ok()) {
        error_ = result.error;
        if (action == "ticket") {
          mint_ = false;
          mint_at = Clock::now() + std::chrono::seconds(60);
        }
        changed = true;
        continue;
      }
      error_.clear();
      const auto json = net::Json::parse(result.social_json);
      if (!json)
        continue;
      if (action == "ticket")
        ticket_ = (*json)["ticket"].as_string();
      else if (action == "resolve") {
        names_.fill({});
        for (const auto &n : (*json)["names"].items()) {
          const int s = static_cast<int>(n["seat"].as_number(-1));
          if (s >= 0 && s < 4)
            names_[s] = n["username"].as_string();
        }
      } else {
        state_ = *json;
        if (action != "state") {
          names_.fill({});
          resolve_ = true;
        }
      }
      changed = true;
    }
  }
};
} // namespace tools
