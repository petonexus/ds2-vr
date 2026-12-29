// A close blow on the guard, as both hands feel it: stronger on the side that it came from, one tap when the game only softened
// it and two when it stopped it. How strong is judged in the headset.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

#include "core/pose.h"
#include "core/rumble.h"

namespace core {

struct GuardBlow {
    Vec3 push;             // where the blow pushes the player, in the axes of the body: right, forward, up. Its length says how hard
    bool stopped = false;  // by the guard, or else only softened
};

// Left, right.
inline std::array<Tick, 2> GuardTicks(const GuardBlow& blow) {
    constexpr float kLeast = 0.55f, kForPush = 0.15f;  // every recorded blow of a hand or a blade had a push of one
    constexpr float kFarSide = 0.3f;                   // what is left on the other hand of a blow right from the side
    constexpr std::uint64_t kLasts = 45, kSecond = 90;
    // A blow from above also has a side, in the little that it pushes sideways. Below this there is none to tell.
    constexpr float kLevel = 0.05f;
    const float hard = Length(blow.push), level = std::hypot(blow.push.x, blow.push.y);
    const float from_right = level > kLevel ? -blow.push.x / level : 0;
    const float near_side = std::min(kLeast + kForPush * hard, 1.0f);
    const auto tick = [&](float toward) {
        const float share = 1 - (1 - kFarSide) * std::max(-toward, 0.0f);
        return Tick{near_side * share, kLasts, blow.stopped ? kSecond : 0, 0, 0, TickRank::Blow};
    };
    return {tick(-from_right), tick(from_right)};
}

// Between the game's thread, where a blow lands, and the frame of the session that lets the hands feel it.
class GuardFeel {
public:
    static constexpr std::uint64_t kRestMs = 120;  // the game may report one blow for more than one part of the body
    static constexpr std::uint64_t kLateMs = 250;  // a blow that is felt later than this would seem to be another one

    // Whether the hands get to feel it.
    bool Hit(std::uint64_t now, const GuardBlow& blow) {
        if (hit_ && now - at_ < kRestMs) return false;
        hit_ = true;
        at_ = now;
        waiting_ = GuardTicks(blow);
        return true;
    }

    std::array<Tick, 2> Take(std::uint64_t now) {
        if (now > at_ + kLateMs) waiting_ = {};
        return std::exchange(waiting_, {});
    }

private:
    bool hit_ = false;
    std::uint64_t at_ = 0;
    std::array<Tick, 2> waiting_{};
};

}  // namespace core
