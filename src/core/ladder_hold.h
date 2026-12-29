// A ladder as the tracked hands have it before them, and the place where a closed hand holds it. The session decides what a
// hand holds and the game side draws the glove there, both by these.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

#include "core/arm_ik.h"
#include "core/pose.h"

namespace core {

inline constexpr float kRungGap = .25f;  // metres, on every ladder of the game

// In the frame of the grips, in metres. It moves there as the player climbs.
struct LadderSpot {
    Vec3 foot;        // midway between its rails
    Vec3 across, up;  // unit: along the rungs, and along the rails
    float width = 0;  // between the rails, or zero when the game knows of none
    float first = 0;  // from the foot up to the lowest rung,
    float top = 0;    // to where the rails end
    float body = 0;   // and to the player

    Vec3 At(float along, float aside) const { return foot + up * along + across * aside; }
    // Up from here the game takes the player off the top within a few steps: it does so from 2 to 2.5 m under the end of the ladder.
    bool NearTheTop() const { return body > top - 3.5f; }
};

struct LadderHold {
    bool rail = false;
    float along = 0, aside = 0;  // metres up from the foot, and along the rungs from the middle
    int way = 1;                 // the thumb points along the bar, or against it with -1
};
using LadderHolds = std::array<std::optional<LadderHold>, 2>;  // left, right

inline float RungNear(const LadderSpot& spot, float along) {
    const float last = (std::max)(std::floor((spot.top - spot.first) / kRungGap + .01f), 0.f);
    return spot.first + kRungGap * std::clamp(std::round((along - spot.first) / kRungGap), 0.f, last);
}

// What a hand that closes takes hold of: the nearest rung or rail, and of two that are as near the one that lies along the fist.
// Nothing when it closes away from the ladder.
inline std::optional<LadderHold> TakeLadder(const LadderSpot& spot, const Pose& grip, std::size_t side) {
    constexpr float kDeep = .25f, kBeside = .12f, kBeyond = .15f;
    constexpr float kArms = .34f;  // hands are held this far apart whatever the ladder: its rails can be 23 cm from each other
    constexpr float kAskew = .06f;     // metres that a bar right across the fist seems farther than one along it
    constexpr float kHalfFist = .05f;  // a fist on a rung is all on it, and not half on the rail
    constexpr float kHalfWidth = .22f;  // without rails
    const auto from = grip.position - spot.foot;
    const float along = Dot(from, spot.up), aside = Dot(from, spot.across), deep = Dot(from, Cross(spot.across, spot.up));
    const float half = spot.width > 0 ? spot.width / 2 : kHalfWidth, inner = (std::max)(half - kHalfFist, 0.f);
    if (!(std::abs(deep) <= kDeep && std::abs(aside) <= (std::max)(half + kBeside, kArms) && along >= spot.first - kBeyond &&
          along <= spot.top + kBeyond)) return {};
    const auto thumb = Rotate(grip.orientation, {0, 0, -1});
    const float rung = RungNear(spot, along);
    const float to_rung = std::hypot(along - rung, (std::max)(std::abs(aside) - inner, 0.f)) +
                          kAskew * (1 - std::abs(Dot(thumb, spot.across)));
    const float to_rail = std::abs(std::abs(aside) - half) + kAskew * (1 - std::abs(Dot(thumb, spot.up)));
    // A fist that is square to the bar could turn either way. Knuckles up on a rung and the thumb up on a rail are the usual ones.
    constexpr float kUsual = .3f;
    if (spot.width > 0 && to_rail < to_rung)
        return LadderHold{true, std::clamp(along, spot.first - .1f, (std::max)(spot.top, spot.first)), std::copysign(half, aside),
                          Dot(thumb, spot.up) + kUsual < 0 ? -1 : 1};
    const Vec3 inward{side ? -1.f : 1.f, 0, 0};
    return LadderHold{false, rung, std::clamp(aside, -inner, inner), Dot(thumb + inward * kUsual, spot.across) < 0 ? -1 : 1};
}

// The controller whose glove is closed round that bar. The wrist keeps the player's own turn about it.
inline Pose LadderGrip(const LadderSpot& spot, const LadderHold& hold, const Pose& grip) {
    const auto bar = (hold.rail ? spot.up : spot.across) * static_cast<float>(hold.way);
    const auto turn = RotationBetween(Rotate(grip.orientation, {0, 0, -1}), bar);
    return {Multiply(turn, grip.orientation), spot.At(hold.rail ? hold.along : RungNear(spot, hold.along), hold.aside)};
}

}  // namespace core
