// The left hand on the barrel of a long gun, above it, beside it or below, where the player closed it. The barrel counts as a
// tube around the line that the game's own muzzle gives. All of it is in the axes of the right grip, where the gun does not move:
// the barrel along -Y, the gun's up along -Z, its left along -X.
#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

#include "core/gun_hand.h"
#include "core/hand_curl.h"
#include "core/support_grip.h"

namespace core {

// How far the fingers go round the tube.
inline constexpr HandCurl kAroundBarrel{.72f, .75f, .85f};

struct BarrelHold {
    Pose hand;   // on the tube
    float gap;   // from the hand that closed to there
};

// Where a left hand that closes at `hand` holds the barrel. Nothing when it holds it as the game does at `place`, when its palm
// does not face the barrel, or when it is off the tube.
//
// Use palm orientation to tell which side the hand came from. The controller can be high even in the regular grip.
//
// `sight` is how far ahead of the right grip a sight on top of the gun ends. A hand from above lies ahead of it, if that is a few
// centimetres away, and otherwise where the game has it. The aim takes the hand from where it closed in both cases.
inline std::optional<BarrelHold> HoldBarrel(const BarrelLine& barrel, const Pose& hand, const Pose& place, float sight = 0) {
    constexpr float kHalfHand = .05f, kSlide = .06f, kFromAbove = .6f;
    constexpr float kReach = .06f, kMuzzle = .05f;  // metres off the tube, and kept free at the end of the barrel
    constexpr float kAsTheGame = .574f;             // cosine of 55 degrees between two palms
    constexpr float kFaces = .5f;                   // how much of the palm looks across the barrel, and not along it
    constexpr float kAcross = .77f, kAlong = .638f; // the fingers cross the barrel by 50 degrees at least, as the game's do
    const float length = Length(barrel.forward);
    if (!(std::abs(length - 1) < .01f)) return {};
    const auto axis = barrel.forward * (1 / length);
    if (axis.y > -.9f) return {};  // a heavy gun lies along the thumb and has its own two places
    if (AtReceiver({}, hand.position)) return {};
    const auto across = [&](Vec3 v) { return v - axis * Dot(v, axis); };
    const float ahead = Dot(hand.position - barrel.origin, axis);
    if (ahead > -kMuzzle) return {};
    const auto facing = across(Rotate(hand.orientation, {1, 0, 0})), usual = across(Rotate(place.orientation, {1, 0, 0}));
    const float faces = Length(facing), known = Length(usual);
    if (!(faces > kFaces)) return {};
    const auto palm = facing * (1 / faces);
    if (known > kFaces && Dot(palm, usual) > kAsTheGame * known) return {};
    // As far from the line as the game's own hand is on this gun.
    const float radius = std::clamp(Length(across(place.position - barrel.origin)), .02f, .05f);
    auto on_tube = barrel.origin + axis * ahead - palm * radius;
    const float gap = Length(hand.position - on_tube);
    if (!(gap <= kReach)) return {};
    if (const float behind = on_tube.y + sight + kHalfHand; palm.z > kFromAbove && sight > 0 && behind > 0) {
        if (behind > kSlide || ahead + behind > -kMuzzle) return BarrelHold{place, gap};
        on_tube = on_tube - axis * (behind / axis.y);
    }
    // The hand keeps the turn that the player gave it, as far as its fingers still go round the tube. One that points straight
    // along the barrel goes over the top or to the right, as a left arm does.
    const auto round = Cross(axis, palm);
    const auto fingers = Rotate(hand.orientation, {0, -1, 0});
    float over = Dot(fingers, round), along = Dot(fingers, axis);
    const float flat = std::hypot(over, along);
    if (flat > .01f) over /= flat, along /= flat;
    if (std::abs(over) < kAcross) {
        const bool natural = std::abs(over) < .15f;
        over = std::copysign(kAcross, natural ? round.x - round.z : over);
        along = std::copysign(kAlong, along);
    }
    const auto knuckles = round * over + axis * along;
    return BarrelHold{{FromAxes(palm, knuckles * -1, Cross(palm, knuckles * -1)), on_tube}, gap};
}

// The left hand on the barrel with its fingers crossing it the other way: the palm where it is, the wrist on the other side.
inline Pose CrossedOver(const BarrelLine& barrel, const Pose& held) {
    const auto axis = barrel.forward * (1 / Length(barrel.forward)), palm = Rotate(held.orientation, {1, 0, 0});
    const auto round = Cross(axis, palm), fingers = Rotate(held.orientation, {0, -1, 0});
    const auto knuckles = fingers - round * (2 * Dot(fingers, round));
    return {FromAxes(palm, knuckles * -1, Cross(palm, knuckles * -1)), held.position};
}

// Whether the forearm of this hold comes from the other side of the barrel by now. A gun that turns far to the right brings the left
// shoulder to its right side, and a wrist that stays on the left draws the sleeve through it. `crossed` is the answer so far: it
// changes at 60 degrees between the fingers and the arm, more than a wrist bends sideways, and goes back at 45.
inline bool ComesAcross(const BarrelLine& barrel, const Pose& held, Vec3 shoulder, bool crossed) {
    constexpr float kOver = 1.0472f, kBack = .7854f;
    const auto axis = barrel.forward * (1 / Length(barrel.forward));
    const auto round = Cross(axis, Rotate(held.orientation, {1, 0, 0})), reach = held.position - shoulder;
    const auto fingers = Rotate(held.orientation, {0, -1, 0});
    const float over = Dot(reach, round), along = Dot(reach, axis);
    if (!(along > .05f)) return crossed;
    const float arm = std::atan2(over, along), hand = std::atan2(Dot(fingers, round), Dot(fingers, axis));
    return std::abs(hand - arm) > (crossed ? kBack : kOver) && std::abs(hand + arm) < std::abs(hand - arm);
}

}  // namespace core
