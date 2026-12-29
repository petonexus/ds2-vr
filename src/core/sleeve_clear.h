// An arm that holds a long gun by its barrel, and how far its elbow has to swing so that the sleeve does not run through the gun.
// The hand stays where it is, so the elbow can only go round the line from the shoulder to the wrist.
#pragma once

#include <algorithm>
#include <cmath>

#include "core/arm_ik.h"
#include "core/gun_hand.h"

namespace core {

// The arm as it is drawn now, in any axes that the gun shares.
struct SleeveLine {
    Vec3 shoulder, elbow, wrist;
};

// Two boxes along the line of the muzzle: stock, receiver and magazine, and then the barrel. The game's rifles and light machine
// guns lie in them, some shorter ones with room to spare. `grip` is the right grip, `barrel` the muzzle in its axes.
class GunBody {
public:
    GunBody(const Pose& grip, const BarrelLine& barrel) : ahead_(Rotate(grip.orientation, barrel.forward * (1 / Length(barrel.forward)))) {
        const auto up = Rotate(grip.orientation, {0, 0, -1});
        up_ = up - ahead_ * Dot(up, ahead_);
        up_ = up_ * (1 / Length(up_));
        right_ = Cross(ahead_, up_);
        muzzle_ = grip.position + Rotate(grip.orientation, barrel.origin);
        grip_ = Dot(grip.position - muzzle_, ahead_);
    }
    // From a point to the gun, negative inside it.
    float Distance(Vec3 point) const {
        const auto off = point - muzzle_;
        const Vec3 at{Dot(off, right_), Dot(off, ahead_), Dot(off, up_)};
        return std::min(Box(at, {-.03f, grip_ - .25f, -.09f}, {.03f, grip_ + .26f, .04f}), Box(at, {-.03f, grip_ + .26f, -.04f}, {.03f, 0, .03f}));
    }

private:
    static float Box(Vec3 at, Vec3 low, Vec3 high) {
        const Vec3 out{std::max(low.x - at.x, at.x - high.x), std::max(low.y - at.y, at.y - high.y), std::max(low.z - at.z, at.z - high.z)};
        const Vec3 off{std::max(out.x, 0.f), std::max(out.y, 0.f), std::max(out.z, 0.f)};
        return Length(off) + std::min(0.f, std::max({out.x, out.y, out.z}));
    }
    Vec3 ahead_, up_, right_, muzzle_;
    float grip_;
};

inline SleeveLine Swung(const SleeveLine& arm, float turn) {
    const auto reach = arm.wrist - arm.shoulder;
    const auto axis = reach * (std::sin(turn / 2) / Length(reach));
    return {arm.shoulder, arm.shoulder + Rotate({axis.x, axis.y, axis.z, std::cos(turn / 2)}, arm.elbow - arm.shoulder), arm.wrist};
}

// How deep the sleeve stands in the gun, in metres: 0 is an arm that passes it. At the hand the sleeve lies on the barrel, so
// there it may come as near as the wrist is, and the upper arm counts from its middle on: the rest hides in the shoulder.
inline float SleeveInGun(const SleeveLine& arm, const GunBody& gun) {
    constexpr float kSleeve = .04f, kNear = .30f;  // half as thick as the sleeve, and the part of the forearm next to the hand
    const float at_wrist = std::min(kSleeve, gun.Distance(arm.wrist));
    float deep = 0;
    for (int step = 0; step <= 12; ++step) {
        const float along = step / 12.f;  // from the elbow to the wrist
        const float room = along > 1 - kNear ? std::lerp(at_wrist, kSleeve, (1 - along) / kNear) : kSleeve;
        deep = std::max(deep, room - gun.Distance(arm.elbow + (arm.wrist - arm.elbow) * along));
    }
    for (int step = 0; step < 6; ++step) deep = std::max(deep, kSleeve - gun.Distance(arm.elbow + (arm.shoulder - arm.elbow) * (step / 12.f)));
    return deep;
}

// The turn about the reach, in radians, that brings the sleeve out of the gun with the least swing of the elbow, 0 for an arm that
// passes it as it is. `now` is the swing that the drawn arm already has: of two ways out that are nearly as good it keeps its own.
// `up` is the player's: an elbow lifted far over the shoulder stands before the eyes, and some sleeve in the gun is better than that.
inline float SleeveSwing(const SleeveLine& arm, const GunBody& gun, Vec3 up, float now) {
    constexpr float kStep = .0523599f, kMost = 2.7f;  // three degrees, and 155 of them
    constexpr float kTurn = .008f, kStay = .003f;     // what a radian of swing may cost, in metres of sleeve left in the gun
    constexpr float kLevel = .10f, kLift = .5f;       // and each metre of the elbow above this height over the shoulder
    const float reach = Length(arm.wrist - arm.shoulder);
    if (!(reach > .05f) || !std::isfinite(reach) || SleeveInGun(arm, gun) <= 0) return 0;
    float best = 0, least = INFINITY;
    for (float turn = -kMost; turn <= kMost; turn += kStep) {
        const auto swung = Swung(arm, turn);
        const float lift = std::max(0.f, Dot(swung.elbow - arm.shoulder, up) - kLevel);
        const float cost = SleeveInGun(swung, gun) + kLift * lift + kTurn * std::abs(turn) + kStay * std::abs(turn - now);
        if (cost < least) least = cost, best = turn;
    }
    return best;
}

}  // namespace core
