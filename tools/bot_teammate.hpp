#pragma once

#include "spikebot_rules.hpp"

#include <atomic>
#include <cstdio>
#include <memory>
#include <numbers>
#include <thread>

namespace tools::spikebot {

enum class Fighter : uint8_t { spike, white, linda, tenshin, mikhail };
inline constexpr std::array<const char*, 5> kFighterNames{"Spike", "White", "Linda", "Tenshin", "Mikhail"};

enum class Order : uint8_t { follow, hold, free, forward };
inline constexpr Order kDefaultOrder = Order::free;
inline constexpr std::array<const char*, 4> kOrderNames{"Follow me", "Hold here", "Fight freely", "Go ahead"};
inline constexpr int kQuit = 'Q', kAccountOn = 'U', kAccountOff = 'L';
inline constexpr int message(Order order, int formation = 1) {
    return 'a' + 3 * static_cast<int>(order) + formation;
}

// This pipe belongs to the launcher. Its EOF also covers the owner crashing.
struct Orders {
    std::atomic<unsigned> latest{message(kDefaultOrder)};
    std::atomic<bool> closed{false}, mikhail_account{false};

    static std::shared_ptr<Orders> from_parent() {
        auto orders = std::make_shared<Orders>();
        std::thread([orders] {
            for (unsigned sequence = 1;; ++sequence) {
                const int byte = std::getchar();
                if (byte == EOF || byte == kQuit) break;
                if (byte == kAccountOn || byte == kAccountOff) orders->mikhail_account = byte == kAccountOn;
                if (byte >= 'a' && byte < 'a' + 12)
                    orders->latest = (sequence << 8) | static_cast<unsigned>(byte);
            }
            orders->closed = true;
        }).detach();
        return orders;
    }
};

class Teammate {
public:
    explicit Teammate(Fighter fighter = Fighter::spike) : fighter_(fighter) {}

    Inputs sample(const View& view, std::size_t owner, uint64_t frame, unsigned command, bool owner_playing, const std::optional<Character>& master_gate = {}, bool extra_fighter_page = false, bool mikhail_account = false) {
        const Character bot = character(view, me(view));
        const Character human = character(view, ram::kPlayer + static_cast<uint32_t>(owner) * ram::kSlot);
        const uint16_t game_mode = view.read16(0x10400A);
        // A player can have 0x40 set while moving on stairs and still have a
        // usable position. Keep following (and steering) through those frames.
        const bool active = (game_mode >> 8) == 7 && (live_flags(view, bot) & ~kSkipEnemyTarget);
        const bool owner_active = owner_playing && (live_flags(view, human) & ~kSkipEnemyTarget);
        const uint32_t grid = view.read32(view.r13() - 7832);
        const uint32_t area = view.read32(0x11BA90);
        const uint16_t phase = area_phase(view);
        if (area != area_ || grid != grid_) {
            area_ = area;
            grid_ = grid;
            barred_.clear();
            anchor_.reset();
            exit_.reset();
            moving_ = false;
            stalled_ = 0;
            attack_ = -1;
            jump_until_ = 0;
            floor_ = {};
            refresh_at_ = 0;
            decide_at_ = 0;
        }
        if (phase != phase_) {
            phase_ = phase;
            barred_.clear();
            refresh_at_ = decide_at_ = 0;
        }
        if (command != command_) {
            const auto next = static_cast<Order>(((command & 0xFF) - 'a') / 3);
            formation_ = static_cast<int>(((command & 0xFF) - 'a') % 3) - 1;
            if (next == Order::hold) anchor_ = active ? std::optional(bot) : std::nullopt;
            attack_ = -1;
            jump_until_ = 0;
            order_ = next;
            command_ = command;
            decide_at_ = 0;
            std::printf("bot-control: order %u at frame %llu\n", command & 0xFF, static_cast<unsigned long long>(frame));
            std::fflush(stdout);
        }
        if (!active) {
            if (was_active_) {
                was_active_ = false;
                attack_ = -1;
                jump_until_ = 0;
                decide_at_ = 0;
            }
            if (!owner_playing && !ever_played_) return {};
            return arcade_input(view, game_mode, frame, extra_fighter_page, mikhail_account);
        }
        if (!was_active_) {
            std::printf("bot-control: %s %s at frame %llu\n", ever_played_ ? "back in play as" : "playing",
                        kFighterNames[static_cast<std::size_t>(fighter_)], static_cast<unsigned long long>(frame));
            std::fflush(stdout);
            was_active_ = ever_played_ = true;
        }
        if (order_ == Order::hold && !anchor_) anchor_ = bot;
        if (frame >= decide_at_) decide(view, bot, owner_active ? std::optional(human) : std::nullopt, frame, master_gate);
        Inputs inputs = moving_ ? steer(view, aim_.x - bot.x, aim_.z - bot.z) : Inputs{};
        if (jump_until_ > frame) inputs.controls &= press({Jump}).controls;
        if (attack_ >= 0) {
            const auto& move = combat_[static_cast<std::size_t>(attack_)];
            if (const auto age = frame - attack_at_; age < static_cast<uint64_t>(move.length))
                inputs.controls &= move.inputs(static_cast<int>(age)).controls;
        }
        return inputs;
    }

private:
    static constexpr uint16_t kSkipEnemyTarget = 0x40;

    Inputs arcade_input(const View& view, uint16_t game_mode, uint64_t frame, bool extra_fighter_page, bool mikhail_account) const {
        const bool mikhail_bot = fighter_ == Fighter::mikhail;
        const bool wants_mikhail = mikhail_bot && mikhail_account;
        // Continue uses a horizontal row. Repeated right taps reach the
        // extra page from any native fighter when it isn't preselected.
        if (mikhail_bot && (view.read32(0x106004) & 0x200))
            return frame % 8 == 0 ? press({!wants_mikhail || extra_fighter_page ? Beat : Right}) : Inputs{};
        // After the fighter is locked, take the default route choice.
        if (game_mode == 0x0503 && frame % 16 < 3) return press({Beat});
        // The arcade's fighter-select task is also used on a continue.
        const uint32_t task = view.read32(view.r13() - 16076);
        constexpr uint32_t kFighterSelect = 0x75D68;
        if (task >= 0x100000 && task < 0x1FFF90 && (view.read32(task) & 1) &&
            view.read32(task + 0x0C) == kFighterSelect) {
            // The selector ignores directions while the portrait changes and
            // sets bit 0x10 once it has accepted a fighter.
            if ((view.read16(task + 0x40) & 0xFF) != 0 || (view.read32(task + 0x68) & 0x10)) return {};
            const unsigned selected = view.read16(task + 0x2C) >> 8;
            const unsigned wanted = static_cast<unsigned>(mikhail_bot && !wants_mikhail ? Fighter::white : fighter_);
            // Fighter IDs on screen, by row: Spike, Linda / Tenshin, White.
            constexpr std::array<unsigned, 4> cell{0, 3, 1, 2};
            if (selected >= cell.size() || frame % 8 != 0) return {};
            if (wants_mikhail) {
                if (extra_fighter_page) return press({Beat});
                return press({(cell[selected] & 1) ? Right : Left});
            }
            if (selected == wanted) return press({Beat});
            if ((cell[selected] ^ cell[wanted]) & 1)
                return press({(cell[wanted] & 1) ? Right : Left});
            return press({(cell[wanted] & 2) ? Down : Up});
        }
        const unsigned mode = game_mode >> 8;
        if (mode != 3 && mode != 7) return {};
        const uint64_t at = frame % 48;
        if (at < 3) return {static_cast<uint8_t>(0xFF & ~kCoin), 0xFF};
        if (at >= 12 && at < 15) return {static_cast<uint8_t>(0xFF & ~kStart), 0xFF};
        return {};
    }

    static uint16_t live_flags(const View& view, const Character& ch) {
        if (ch.health == 0 || !std::isfinite(ch.x) || !std::isfinite(ch.y) || !std::isfinite(ch.z)) return 0;
        return view.read16(ch.base + ram::kLive) >> 8;
    }

    static float distance(const Character& a, const Character& b) {
        return std::hypot(a.x - b.x, a.z - b.z) + 2 * std::fabs(a.y - b.y);
    }

    // The character and camera headings are the game's 16-bit turns.
    static float radians(uint16_t heading) {
        return static_cast<float>(heading) * (2 * std::numbers::pi_v<float> / 65536);
    }

    static Inputs steer(const View& view, float dx, float dz) {
        if (std::hypot(dx, dz) < 0.16f || !std::isfinite(dx) || !std::isfinite(dz)) return {};
        const float up = radians(view.read16(0x11D4AA));
        const float heading = std::atan2(-dx, -dz);
        const int direction = static_cast<int>(std::lround((up - heading) * (4 / std::numbers::pi_v<float>))) & 7;
        return press({kWalk[direction][0], kWalk[direction][1]});
    }

    void decide(const View& view, const Character& bot, const std::optional<Character>& human, uint64_t frame,
                const std::optional<Character>& master_gate) {
        decide_at_ = frame + 12;
        if (frame >= refresh_at_) {
            floor_ = read_floor(view);
            refresh_at_ = frame + 180;
        }
        Character target = bot;
        if (order_ == Order::hold) target = *anchor_;
        if (human && (order_ == Order::follow || order_ == Order::forward)) target = *human;
        if (human && order_ == Order::forward && floor_.valid() && distance(bot, *human) < 15) {
            const float heading = radians(view.read16(human->base + 0x2A));
            const float forward_x = -std::sin(heading), forward_z = -std::cos(heading);
            for (float ahead : {7.0f, 4.0f, 2.0f}) {
                Character candidate = *human;
                const float side = ahead * 0.55f * static_cast<float>(formation_);
                candidate.x += forward_x * ahead - forward_z * side;
                candidate.z += forward_z * ahead + forward_x * side;
                for (float y : floor_.heights(candidate.x, candidate.z)) {
                    if (std::fabs(y - human->y) > 1.0f) continue;
                    candidate.y = y;
                    const auto way = path(bot, candidate);
                    if (distance(bot, candidate) < 2.0f ||
                        (!way.empty() && std::hypot(way.back().x - candidate.x, way.back().z - candidate.z) < 1.6f)) {
                        target = candidate;
                        break;
                    }
                }
                if (target.x != human->x || target.z != human->z) break;
            }
        }
        const bool regrouping = human && (order_ == Order::follow || order_ == Order::forward) && distance(bot, *human) > 5.0f;
        const auto foes = enemies(view);
        const bool free = order_ == Order::free;
        const Character* foe = nullptr;
        float closest = 1e9f;
        for (const Character& enemy : foes) {
            const uint16_t flags = live_flags(view, enemy);
            if (!flags || (flags & kSkipEnemyTarget)) continue;
            if (order_ == Order::hold && distance(enemy, target) > 4.0f) continue;
            if (order_ == Order::follow && human && distance(enemy, target) > 8 && distance(enemy, bot) > 3.2f) continue;
            if (order_ == Order::forward && human && distance(enemy, target) > 5 && distance(enemy, bot) > 3.2f) continue;
            const float d = distance(enemy, bot);
            if (free && (phase_ & ram::kPhaseBoss)) {
                if (!foe || enemy.max_health > foe->max_health || (enemy.max_health == foe->max_health && d < closest))
                    foe = &enemy, closest = d;
            } else if (d < closest) {
                foe = &enemy;
                closest = d;
            }
        }
        const float leash = order_ == Order::hold ? 1.2f : order_ == Order::follow ? 3.4f : 2.1f;
        bool fighting = false, gate = false;
        if (foe && (free || (!regrouping && (closest < 2.6f || distance(bot, target) < leash)))) {
            target = *foe;
            fighting = true;
        } else if (free && (phase_ & ram::kPhaseGate)) {
            // Some linked slaves have no arrow. The same floor's gate objects
            // identify standing gates even on those cabinets.
            const Character arrow = master_gate.value_or(Character{0, 0, 0, view.readf(ram::kArrowTarget),
                                                                    view.readf(ram::kArrowTarget + 4) - 1.3f,
                                                                    view.readf(ram::kArrowTarget + 8)});
            const bool has_arrow = std::isfinite(arrow.x) && std::isfinite(arrow.y) && std::isfinite(arrow.z) &&
                                   (arrow.x != 0 || arrow.z != 0);
            float best = 1e9f;
            for (const auto& object : gate_objects(view, floor_)) {
                if (!(object.flags & 0x01000000u) || (object.flags & 0x04000000u)) continue;
                // Wall records describe the bottoms of collision planes.
                // The arrow and nearby walkable floors locate the gate at fighting height.
                Character candidate{0, 0, 0, object.x, has_arrow ? arrow.y : bot.y, object.z};
                if (!has_arrow) {
                    const auto heights = floor_.heights(candidate.x, candidate.z);
                    const auto floor = std::min_element(heights.begin(), heights.end(), [&](float a, float b) {
                        return std::fabs(a - bot.y) < std::fabs(b - bot.y);
                    });
                    if (floor != heights.end()) candidate.y = *floor;
                }
                const float d = distance(has_arrow ? arrow : bot, candidate);
                if (std::isfinite(d) && d < best) best = d, target = candidate, gate = true;
            }
            if (!gate && has_arrow) target = arrow, gate = true;
            if (gate) {
                // Remember a point past the gate for linked cabinets without
                // an arrow when the wall disappears.
                const float dx = target.x - bot.x, dz = target.z - bot.z;
                if (const float length = std::hypot(dx, dz); length > 2.0f) {
                    exit_ = target;
                    exit_->x += dx * (3.0f / length);
                    exit_->z += dz * (3.0f / length);
                }
            }
        } else if (free && (phase_ & (8 | 32)) && exit_) {
            target = *exit_;
        }

        if (frame >= clear_barred_at_) {
            barred_.clear();
            clear_barred_at_ = frame + 360;
        }
        if (moving_ && distance(bot, last_position_) < 0.22f) ++stalled_;
        else stalled_ = 0;
        last_position_ = bot;
        if (stalled_ >= 5) {
            if (const int cell = floor_.cell(aim_.x, aim_.z); cell >= 0) barred_.insert(cell);
            if (barred_.size() > 24) barred_.clear();
            stalled_ = 0;
            moving_ = false;
            decide_at_ = frame + 30;
            if (foe && closest < 2.8f) {
                if (!regrouping) target = *foe, fighting = true;
                else if (frame >= jump_until_ + 34) jump_until_ = frame + kJumpHold;
            } else if (!gate && !regrouping) {
                return;
            }
        }
        const float off = distance(bot, target);
        const auto way = off > 1.0f ? path(bot, target) : std::vector<Waypoint>{};
        const auto next = next_on_way(way, bot.x, bot.y, bot.z);
        const int here = floor_.cell(bot.x, bot.z), there = floor_.cell(target.x, target.z);
        const bool wall = here >= 0 && there >= 0 &&
                          floor_.blocked(here, there, bot.x, bot.z, target.x, target.z, std::max(bot.y, target.y));
        const bool attack_close = (gate && (off < 2.6f || (off < 6 && way.size() < 2))) || (fighting && off < 2.8f && !wall);
        moving_ = off > (attack_close ? 0.9f : fighting || gate ? 1.0f : leash);
        aim_ = {target.x, target.y, target.z, false};
        if (next && moving_ && (!attack_close || std::fabs(target.y - bot.y) > 0.8f)) aim_ = *next;
        if (aim_.jump && frame >= jump_until_ + 34) jump_until_ = frame + kJumpHold;
        if (regrouping && closest < 1.25f && moving_ && frame >= jump_until_ + 55)
            jump_until_ = frame + kJumpHold;
        if (attack_close) {
            if (attack_ < 0 || frame - attack_at_ >= static_cast<uint64_t>(combat_[static_cast<std::size_t>(attack_)].length)) {
                attack_at_ = frame;
                constexpr int beat = 0, charge = 1, sweep = 3, homing = 4, heavy_charge = 7;
                if (gate) attack_ = (++combos_ % 3 == 0) ? beat : charge;
                else if (off > 2.2f) attack_ = homing;
                else {
                    const int mix = ++combos_ % 6;
                    attack_ = mix == 0 ? heavy_charge : mix == 3 ? sweep : beat;
                }
            }
        } else {
            attack_ = -1;
        }
        if (static const bool trace = std::getenv("SPIKEOUT_TEST_BOT_NAV") != nullptr; trace) {
            std::printf("bot-nav: %llu P%zu order %d, here %.2f %.2f %.2f, target %.2f %.2f %.2f, "
                        "aim %.2f %.2f %.2f, %zu steps, move %d, attack %d\n",
                        static_cast<unsigned long long>(frame), view.player() + 1, static_cast<int>(order_),
                        static_cast<double>(bot.x), static_cast<double>(bot.y), static_cast<double>(bot.z),
                        static_cast<double>(target.x), static_cast<double>(target.y), static_cast<double>(target.z),
                        static_cast<double>(aim_.x), static_cast<double>(aim_.y), static_cast<double>(aim_.z),
                        way.size(), moving_, attack_);
        }
    }

    std::vector<Waypoint> path(const Character& from, const Character& to) const {
        if (!floor_.valid()) return {};
        return plan_way(floor_, from.x, from.y, from.z, to.x, to.y, to.z, barred_, 2500);
    }

    const Fighter fighter_;
    const std::vector<Move> combat_ = moves();
    Floor floor_;
    std::set<int> barred_;
    std::optional<Character> anchor_, exit_;
    Character last_position_{};
    Waypoint aim_{};
    uint64_t refresh_at_ = 0, decide_at_ = 0, attack_at_ = 0, jump_until_ = 0, clear_barred_at_ = 0;
    uint32_t grid_ = 0, area_ = 0;
    uint16_t phase_ = 0;
    unsigned command_ = message(kDefaultOrder);
    Order order_ = kDefaultOrder;
    int formation_ = 0, attack_ = -1, combos_ = 0, stalled_ = 0;
    bool moving_ = false;
    bool was_active_ = false, ever_played_ = false;
};

} // namespace tools::spikebot
