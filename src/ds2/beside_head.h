// A shoulder launcher lies beside the head. Its box is as wide as a chest and reaches from behind the ear to a forearm ahead of the
// trigger, so a hand held before the breast would put the tubes through the player's own face. No real one goes there: this one
// slides to the right along its own axis until it passes the cheek. It never turns, so the shot goes where the hand points.
#pragma once

#include <algorithm>

#include "core/pose.h"
#include "decima/gun_holds.h"

namespace ds2 {

// How far the gun goes, in the axes of both poses. `grip` is the right one, turned as the gun is, and `head` lies between the eyes.
inline core::Vec3 BesideHead(const decima::GunBox& box, const core::Pose& grip, const core::Pose& head) noexcept {
    constexpr float kEye = .032f;  // from the middle of the head to either eye
    // The picture begins 5 cm before the eye and ends 54 degrees to the side. A wall this far off is never cut open in it.
    constexpr float kGap = .07f, kFree = .32f;  // metres: as far as that it keeps the whole way, and from here on it keeps none
    constexpr float kMost = .30f;
    const auto outside = [](float at, float low, float high) {
        const float part = std::clamp((std::max(low - at, at - high) - kGap) / (kFree - kGap), 0.f, 1.f);
        return 1 - part * part * (3 - 2 * part);
    };
    const auto back = core::Conjugate(grip.orientation);
    const auto eye = [&](float side) {
        return decima::InGun(core::Rotate(back, head.position + core::Rotate(head.orientation, {side, 0, 0}) - grip.position));
    };
    const auto left = eye(-kEye), right = eye(kEye);
    const auto middle = (left + right) * .5f;
    const float needed = std::max(left.x, right.x) + kGap - box.low.x;
    const float way = std::clamp(needed, 0.f, kMost) * outside(middle.y, box.low.y, box.high.y) * outside(middle.z, box.low.z, box.high.z) *
                      outside(middle.x, box.low.x - 1, box.high.x);
    return core::Rotate(grip.orientation, {way, 0, 0});
}

}  // namespace ds2
