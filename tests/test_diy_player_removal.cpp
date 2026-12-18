#include "test.hpp"
#include "diy_player_removal.hpp"
#include <array>

namespace {
using Removal = tools::DiyPlayerRemoval;
const auto start = Removal::Clock::time_point{};
struct Session {
    struct Player { uint64_t player; };
    uint64_t room = 42;
    bool host = true, authority = true, accept = true;
    std::array<Player, 2> players{{{11}, {22}}};
    int kicks = 0;
    uint64_t session_id() const { return room; }
    bool hosting() const { return host; }
    bool authority_here() const { return authority; }
    auto damage_players() const { return players; }
    bool remove_player(uint8_t seat, uint64_t player) {
        ++kicks;
        CHECK_EQ(seat, 1);
        CHECK_EQ(player, uint64_t{22});
        return accept;
    }
};
struct Game {
    bool available = true, whole = false, returning = false, held = false;
    bool can_be_whole() const { return available; }
    bool all_whole() const { return whole; }
    bool handing_back() const { return returning; }
    void want_whole(bool on) { held = on; }
};
void queue(Removal& removal) { CHECK(removal.request({42, 1, 22, "guest", "Bot"}, start)); }
}

TEST_CASE("DIY removal waits for a stable whole cabinet, then holds through drop agreement") {
    Removal removal;
    Session session;
    Game game;
    queue(removal);
    CHECK(!removal.request({42, 1, 22, "guest", "Bot"}, start));
    removal.frame(session, &game, true, false, start);
    CHECK_EQ(session.kicks, 0);
    CHECK(game.held);
    game.whole = game.returning = true;
    removal.frame(session, &game, true, false, start);
    CHECK_EQ(session.kicks, 0);
    game.returning = false;
    removal.frame(session, &game, true, false, start);
    CHECK_EQ(session.kicks, 1);
    CHECK(!removal.take_result());
    // The asynchronous drop has not finished. Expiry cannot undo an issued
    // kick or prematurely release the complete board that makes it safe.
    removal.frame(session, &game, true, false, start + std::chrono::seconds(20));
    CHECK(game.held);
    CHECK_EQ(session.kicks, 1);
    session.players[1].player = 0;
    removal.frame(session, &game, true, false, start + std::chrono::seconds(21));
    CHECK(game.held);
    CHECK(!removal.take_result());
    removal.frame(session, &game, true, false, start + std::chrono::seconds(22));
    const auto result = removal.take_result();
    CHECK(result && result->removed);
    CHECK(result && result->request.player_name == "Bot");
    CHECK(!game.held);
    CHECK(!removal.take_result());
}

TEST_CASE("DIY removal cancels before kicking when preparation cannot finish") {
    for (int failure = 0; failure < 6; ++failure) {
        Removal removal;
        Session session;
        Game game;
        queue(removal);
        removal.frame(session, &game, true, false, start);
        CHECK(game.held);
        if (failure == 0) game.available = false;
        if (failure == 1) session.room = 43;
        if (failure == 2) session.host = false;
        if (failure == 3) session.authority = false;
        if (failure == 4) session.players[1].player = 33;
        removal.frame(session, &game, true, false,
                      failure == 5 ? start + std::chrono::seconds(15) : start);
        const auto result = removal.take_result();
        CHECK(result && !result->removed && !result->reason.empty());
        CHECK_EQ(session.kicks, 0);
        CHECK(!game.held);
    }
}

TEST_CASE("DIY removal leaves an original capture hold intact on completion and failure") {
    for (const bool success : {false, true}) {
        Removal removal;
        Session session;
        Game game;
        queue(removal);
        removal.frame(session, &game, true, true, start);
        if (success) {
            game.whole = true;
            removal.frame(session, &game, true, true, start);
            session.players[1].player = 0;
        } else game.available = false;
        removal.frame(session, &game, true, true, start);
        if (success) removal.frame(session, &game, true, true, start);
        CHECK(game.held);
        const auto result = removal.take_result();
        CHECK(result && result->removed == success);
    }
}

TEST_CASE("DIY removal supports all-board play and reports a rejected kick") {
    for (const bool accepted : {false, true}) {
        Removal removal;
        Session session;
        Game game;
        session.accept = accepted;
        queue(removal);
        removal.frame(session, &game, false, false, start);
        CHECK_EQ(session.kicks, 1);
        CHECK(!game.held);
        if (accepted) {
            CHECK(!removal.take_result());
            session.players[1].player = 0;
            removal.frame(session, &game, false, false, start);
            removal.frame(session, &game, false, false, start);
        }
        const auto result = removal.take_result();
        CHECK(result && result->removed == accepted);
    }
}

TEST_CASE("DIY removal cancels a queued request when its room ends") {
    Removal removal;
    queue(removal);
    removal.room_ended();
    const auto result = removal.take_result();
    CHECK(result && !result->removed);
    // Completion is consumed before a new room can queue its request.
    queue(removal);
    removal.room_ended();
}
