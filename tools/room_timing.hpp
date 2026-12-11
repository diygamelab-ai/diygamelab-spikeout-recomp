// The room timing plan (docs/room-timing.md): each machine's input delay D and offset o (how many frames its game runs
// ahead of the room's clock), chosen together for the whole room so that a far player pays for its own distance.
//
// Machine i's buttons for a frame reach machine j t[i][j] frames later; j is then L_ij = t[i][j] + o_j - o_i - D_i
// frames past it (guessed meanwhile; <= 0: on time). For each pair the round trip is paid as delays or guesses whatever
// the offsets; the offsets choose who pays. Rule: L_ij + its jitter <= machine j's window (rollback's 12 frames, 0 without
// rollback: past it, j would wait). Choice: the least cost, sum over i of weight_i * D_i (each player's own lag) + sum over
// j of weight_j * (kGuess * M_j + kStutter * max(0, M_j - room_j)), M_j = max over i of L_ij (machine j's furthest guessing:
// its rollbacks' depth, its screen's corrections; past its room, its stutters), weight_i larger
// the closer player i is to the others (its median distance), so a far pair's cost goes to its far end. Small rooms:
// searched whole (machine 0's offset 0, the others' -kSpan..kSpan, each sender's best delay for them).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace tools {

struct RoomTiming {
    static constexpr std::size_t kSeats = 4;
    static constexpr int kSpan = 12;       // offsets searched, frames either way
    static constexpr int kDelayMost = 20;  // a delay over this: none possible (a far player pays its whole distance before the others pay any)
    static constexpr int kWindow = 12;     // rollback's window: the furthest back any machine can guess at all (tools::rollback::kWindow)
    static constexpr double kGuess = 0.3;  // a frame guessed (its depth, a machine's furthest back), against a frame of lag
    static constexpr double kStutter = 1.2; // and a frame guessed past what that machine re-runs without stutters (its room)
    static constexpr double kMove = 0.02;  // (a frame moved from the plan in use: a little cost, so equal plans don't swap)

    struct Room {
        std::size_t seats = 0;
        std::array<bool, kSeats> in{};                      // a player's machine there (not an empty seat)
        std::array<std::array<double, kSeats>, kSeats> t{}; // frames from i to j (half the round trip)
        std::array<int, kSeats> room{};                      // most frames late each machine re-runs without stutters (0: no rollback)
        std::array<int, kSeats> floor{};                     // the least delay each machine wants (its re-runs stutter less with it)
        std::array<std::array<double, kSeats>, kSeats> jitter{}; // frames later than t that way's late buttons come (its 95th percentile)
        // The furthest back machine j can be at all: rollback's window, or none without rollback
        int window(std::size_t j) const { return room[j] > 0 ? kWindow : 0; }
    };
    struct Plan {
        std::array<int, kSeats> delay{}, offset{};
        double cost = std::numeric_limits<double>::infinity();
        bool ok() const { return std::isfinite(cost); }
    };

    // Each player's weight: closer to the others, more (1 / (1 + its median distance in frames)).
    static std::array<double, kSeats> weights(const Room& r) {
        std::array<double, kSeats> w{};
        for (std::size_t i = 0; i < r.seats; ++i) {
            if (!r.in[i]) continue;
            std::vector<double> d;
            for (std::size_t j = 0; j < r.seats; ++j)
                if (j != i && r.in[j]) d.push_back(0.5 * (r.t[i][j] + r.t[j][i]));
            std::sort(d.begin(), d.end());
            const double median = d.empty() ? 0.0 : d.size() % 2 ? d[d.size() / 2] : 0.5 * (d[d.size() / 2 - 1] + d[d.size() / 2]);
            w[i] = 1.0 / (1.0 + std::max(0.0, median)); // (measured ways can be early: negative)
        }
        return w;
    }
    // How late machine j sees machine i's buttons under a plan (frames; <= 0 on time).
    static double late(const Room& r, const Plan& p, std::size_t i, std::size_t j) {
        return r.t[i][j] + p.offset[j] - p.offset[i] - p.delay[i];
    }
    // A plan's cost (infinite if a machine would have to guess past its window, its jitter in: it would wait for those
    // buttons, the room held): each player's own lag, and each machine's guessing by the furthest back it guesses, past its
    // room the dearer (its own stutters: soft, as a weak PC's room of 1 frame made a hard limit gave the near players
    // delay, 2026-11-26; its player's cost, so a weak far machine pays with its stutters or its own delay) (its rollbacks' depth and corrections are the latest player's,
    // however many: counted once a machine, not once a pair, or a far player's guessing of three looked three times as
    // dear as its own lag, and the plan put the whole distance on its delay).
    static double cost(const Room& r, const Plan& p, const Plan* was = nullptr) { return cost(r, weights(r), p, was); }
    static double cost(const Room& r, const std::array<double, kSeats>& w, const Plan& p, const Plan* was) {
        double c = 0;
        for (std::size_t j = 0; j < r.seats; ++j) {
            if (!r.in[j]) continue;
            c += w[j] * p.delay[j];
            if (was) c += kMove * (std::abs(p.delay[j] - was->delay[j]) + std::abs(p.offset[j] - was->offset[j]));
            double most = 0;
            for (std::size_t i = 0; i < r.seats; ++i) {
                if (i == j || !r.in[i]) continue;
                const double l = late(r, p, i, j);
                if (l + r.jitter[i][j] > r.window(j) + 1e-9) return std::numeric_limits<double>::infinity();
                most = std::max(most, l);
            }
            c += kGuess * w[j] * most + kStutter * w[j] * std::max(0.0, most - r.room[j]);
        }
        return c;
    }
    // The best plan (`was`: the one in use, a little cost for each frame moved from it). `reach` (with `was`): no machine's
    // offset moved further than that from the plan in use (relative to the first player's), so a change comes a step at
    // a time and no machine's timing jumps (a far player moved 11 frames at once, the room waited ~1 s, 2026-11-26);
    // none fitting so near: searched whole.
    static Plan solve(const Room& r, const Plan* was = nullptr, int reach = 0) {
        if (was && reach > 0) {
            const Plan nearby = solve_in(r, was, reach);
            if (nearby.ok()) return nearby;
        }
        return solve_in(r, was, 0);
    }
    static Plan solve_in(const Room& r, const Plan* was, int reach) {
        const auto w = weights(r);
        std::vector<std::size_t> players;
        for (std::size_t i = 0; i < r.seats; ++i)
            if (r.in[i]) players.push_back(i);
        Plan best;
        if (players.empty()) return best;
        Plan p;
        // (every player's offset, the first at 0: offsets only matter apart)
        const std::size_t n = players.size();
        std::array<int, kSeats> o{};
        std::size_t combos = 1;
        for (std::size_t k = 1; k < n; ++k) combos *= 2 * kSpan + 1;
        for (std::size_t c = 0; c < combos; ++c) {
            std::size_t x = c;
            for (std::size_t k = 0; k < n; ++k) {
                o[k] = k == 0 ? 0 : static_cast<int>(x % (2 * kSpan + 1)) - kSpan;
                if (k > 0) x /= 2 * kSpan + 1;
            }
            if (reach > 0) { // (each within `reach` of where it is, the first player's place the zero)
                bool within_reach = true;
                for (std::size_t k = 1; k < n && within_reach; ++k)
                    within_reach = std::abs(o[k] - (was->offset[players[k]] - was->offset[players[0]])) <= reach;
                if (!within_reach) continue;
            }
            p = Plan{};
            for (std::size_t k = 0; k < n; ++k) p.offset[players[k]] = o[k];
            // The delays for these offsets: first the least each sender needs (nobody guessing further back than it can),
            // then each in turn moved to its best with the others' as they are, until none moves (a machine's guessing
            // is its latest sender's: the delays depend on each other)
            bool fits = true;
            for (std::size_t a = 0; a < n && fits; ++a) {
                const std::size_t i = players[a];
                int need = r.floor[i]; // (its own floor first: none below it)
                for (std::size_t b = 0; b < n; ++b) {
                    const std::size_t j = players[b];
                    if (j != i) need = std::max(need, static_cast<int>(std::ceil(r.t[i][j] + r.jitter[i][j] + p.offset[j] - p.offset[i] - r.window(j) - 1e-9)));
                }
                if (need > kDelayMost) fits = false;
                p.delay[i] = need;
            }
            if (!fits) continue;
            for (int round = 0; round < 4; ++round) {
                bool moved = false;
                for (std::size_t a = 0; a < n; ++a) {
                    const std::size_t i = players[a];
                    const int had = p.delay[i];
                    int best_d = had;
                    double best_c = cost(r, w, p, was);
                    for (int d = r.floor[i]; d <= kDelayMost; ++d) { // (never under its floor)
                        if (d == had) continue;
                        p.delay[i] = d;
                        const double cc = cost(r, w, p, was);
                        if (cc < best_c - 1e-12) best_c = cc, best_d = d;
                    }
                    p.delay[i] = best_d;
                    moved = moved || best_d != had;
                }
                if (!moved) break;
            }
            p.cost = cost(r, w, p, was);
            if (!p.ok()) continue;
            // (ties: the offsets nearest level)
            if (p.cost < best.cost - 1e-9 ||
                (std::abs(p.cost - best.cost) <= 1e-9 && spread(p, players) < spread(best, players)))
                best = p;
        }
        if (best.ok()) best.cost = cost(r, w, best, nullptr); // (the plan's own cost, without the moving one)
        return best;
    }

private:
    static int spread(const Plan& p, const std::vector<std::size_t>& players) {
        int s = 0;
        for (const std::size_t i : players) s += std::abs(p.offset[i]);
        return s;
    }
};

} // namespace tools
