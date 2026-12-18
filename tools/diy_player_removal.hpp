#pragma once

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

namespace tools {

// DIY removal only. The window queues a request; the game's own thread uses
// the existing whole-board interfaces before invoking the existing DIY kick.
// No changes to the original drop, capture, recording or wire protocols.
class DiyPlayerRemoval {
public:
    using Clock = std::chrono::steady_clock;
    struct Request {
        uint64_t room = 0;
        uint8_t seat = 0;
        uint64_t player = 0;
        std::string name, player_name;
    };
    struct Result {
        Request request;
        bool removed = false;
        std::string reason;
    };

    bool request(Request request, Clock::time_point now = Clock::now()) {
        std::lock_guard guard(lock_);
        if (pending_ || result_ || !request.room || !request.player) return false;
        pending_ = std::move(request);
        deadline_ = now + std::chrono::seconds(15);
        issued_ = held_ = gone_seen_ = false;
        active_ = true;
        return true;
    }

    // Called after SeatNews and Capture on the shown board's frame end. Thus
    // the original seat_gone has retained the shadow before we release our hold.
    // Session/Game are template parameters so the ordering and failure cases
    // can be exercised without replacing any original implementation.
    template<class Session, class Game>
    void frame(Session& session, Game* game, bool alone, bool capture_busy,
               Clock::time_point now = Clock::now()) {
        if (!active_) return;
        std::lock_guard guard(lock_);
        if (!pending_) return;
        const auto finish = [&](bool removed, const char* reason) {
            if (held_ && alone && game && !capture_busy) game->want_whole(false);
            result_ = Result{std::move(*pending_), removed, reason};
            pending_.reset();
            held_ = issued_ = false;
            active_ = false;
            result_ready_ = true;
        };
        if (session.session_id() != pending_->room || !session.hosting() || !session.authority_here()) {
            finish(false, "The room or host changed.");
            return;
        }
        const auto players = session.damage_players();
        const bool same = pending_->seat < players.size() && players[pending_->seat].player == pending_->player;
        if (issued_) {
            if (!same && gone_seen_) {
                finish(true, "");
            } else {
                // The session thread can complete a drop just after this
                // frame's SeatNews. Keep holding for another frame so the
                // queued seat_gone is certainly consumed before releasing it.
                if (!same) gone_seen_ = true;
                if (alone && game) {
                    game->want_whole(true);
                    held_ = true;
                }
            }
            return;
        }
        if (!same) {
            finish(false, "The player already left or the seat changed.");
            return;
        }
        if (now >= deadline_) {
            finish(false, "Could not prepare the cabinet in time. The player was not removed.");
            return;
        }
        if (alone && game) {
            if (!game->can_be_whole()) {
                finish(false, "A complete cabinet is unavailable. The player was not removed.");
                return;
            }
            game->want_whole(true);
            held_ = true;
            if (!game->all_whole() || game->handing_back()) return;
        }
        std::printf("diy removal: seat %u: complete cabinets ready; requesting removal\n", unsigned(pending_->seat + 1));
        if (!session.remove_player(pending_->seat, pending_->player)) {
            finish(false, "Player could not be removed. Check the room list.");
            return;
        }
        issued_ = true;
    }

    // The game's boards are destroyed when leaving the room, so no original
    // whole-board hold survives this cancellation.
    void room_ended() {
        if (!active_) return;
        std::lock_guard guard(lock_);
        if (pending_) {
            result_ = Result{std::move(*pending_), false, "The room ended."};
            result_ready_ = true;
        }
        pending_.reset();
        held_ = issued_ = false;
        active_ = false;
    }
    std::optional<Result> take_result() {
        if (!result_ready_) return std::nullopt;
        std::lock_guard guard(lock_);
        result_ready_ = false;
        return std::exchange(result_, std::nullopt);
    }

private:
    std::mutex lock_;
    std::optional<Request> pending_;
    std::optional<Result> result_;
    Clock::time_point deadline_{};
    bool issued_ = false, held_ = false, gone_seen_ = false;
    std::atomic<bool> active_{false}, result_ready_{false};
};

} // namespace tools
