#pragma once

#include "games/spikeofe_hooks.hpp"
#include "net/session.hpp"
#include "recomp/context.hpp"
#include "recomp/frame_timing.hpp"

#include <functional>
#include <map>
#include <vector>

namespace tools {

struct FriendlyFireHit {
    uint64_t frame = 0, room = 0, account_generation = 0;
    int index = 0, attacker = 0, victim = 0, hp = 0;
    bool ko = false, dealt = false, thrown_weapon = false;
    net::Session::DamagePlayer from, to;
};

struct FriendlyFireTotals {
    uint64_t hits = 0, hp = 0, ko = 0;

    void add(const FriendlyFireHit& event) {
        ++hits;
        hp += event.hp;
        ko += event.ko;
    }
};

class FriendlyFireCapture {
public:
    using Annotate = std::function<bool(FriendlyFireHit&)>;
    void observe(recomp::Context& context, const recomp::FrameTiming& timing, int local_seat, int seats, Annotate annotate) {
        timing_ = &timing;
        local_seat_ = local_seat;
        seats_ = seats;
        annotate_ = std::move(annotate);
        context.observe_hook(m3::games::kSpikeoutDamageStore, [](recomp::Context& c, uint32_t, void* user) {
            static_cast<FriendlyFireCapture*>(user)->at_store(c);
        }, this);
    }

    // The saved frame number is the next frame that will execute.
    void rewind(uint64_t frame) {
        pending_.erase(pending_.lower_bound(frame), pending_.end());
        ordinal_frame_ = ~0ull;
    }

    template <class Confirmed, class Emit>
    void publish_before(uint64_t frame, Confirmed confirmed, Emit emit) {
        while (!pending_.empty() && pending_.begin()->first < frame && confirmed(pending_.begin()->first)) {
            for (auto& event : pending_.begin()->second) emit(std::move(event));
            pending_.erase(pending_.begin());
        }
    }

private:
    void at_store(recomp::Context& c) {
        constexpr uint32_t base = 0x1A0000, stride = 0x4000;
        const uint32_t character = c.cpu.gpr[14];
        const uint32_t offset = character - base;
        if (offset >= static_cast<uint32_t>(seats_) * stride || offset % stride != 0) return;
        const int victim = static_cast<int>(offset / stride);
        const int attacker = c.read8(character + 0x1BD0);
        if (attacker >= seats_ || attacker == victim || (victim != local_seat_ && attacker != local_seat_)) return;
        // Both callers set this hit's source before subtracting HP.
        const uint32_t caller = c.read32(c.cpu.gpr[1] + 4);
        if (caller != 0x267DC && caller != 0x286A0) return;
        const int before = c.read16(character + 0x3F02);
        const int after = static_cast<uint16_t>(c.cpu.gpr[17]);
        if (after >= before) return;
        FriendlyFireHit hit;
        hit.frame = timing_->frames(), hit.attacker = attacker, hit.victim = victim;
        hit.dealt = attacker == local_seat_;
        hit.thrown_weapon = caller == 0x286A0;
        hit.hp = before - after, hit.ko = after == 0;
        // Count every valid hit for a stable within-frame index, even if signed out.
        if (ordinal_frame_ != hit.frame) ordinal_frame_ = hit.frame, ordinal_ = 0;
        hit.index = ordinal_++;
        if (annotate_(hit)) pending_[hit.frame].push_back(std::move(hit));
    }

    const recomp::FrameTiming* timing_ = nullptr;
    int local_seat_ = 0, seats_ = 0, ordinal_ = 0;
    uint64_t ordinal_frame_ = ~0ull;
    Annotate annotate_;
    std::map<uint64_t, std::vector<FriendlyFireHit>> pending_;
};

} // namespace tools
