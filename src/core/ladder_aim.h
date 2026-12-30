#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

#include "core/head_sample.h"

namespace core {

// Stored in fit.json. The original controls are also the fallback for profiles without this key.
enum class LadderPlacement { Immersive = 0, Stabilized = 1, Head = 2 };

// Looking up to check the top must not shorten the horizontal reach of the placement ray.
// Take the slope once per pull. The origin still follows the eyes and the player can turn.
class LadderSight {
public:
    explicit LadderSight(Quat head) : start_(HeadForward(head)), heading_(start_) {
        rise_ = std::clamp(Rotate(head, {0, 0, -1}).y, -1.f, 0.f);
        run_ = std::sqrt(1.f - rise_ * rise_);
    }

    void Turn(Quat head) {
        const auto forward = Rotate(head, {0, 0, -1});
        // At the zenith a tiny movement can reverse the apparent heading.
        if (std::hypot(forward.x, forward.z) <= .1f || Rotate(head, {0, 1, 0}).y <= 0) return;

        // A short preview can pivot only half a metre away. Extend moderate sweeps by up to ten
        // degrees, relative to the initial pull. Keep fine adjustments and wide turns one-to-one.
        constexpr float degree = std::numbers::pi_v<float> / 180;
        const auto gaze = HeadForward(head);
        const float turn = std::atan2(Cross(start_, gaze).y, Dot(start_, gaze)) / degree;
        const float angle = std::abs(turn);
        const float t = std::clamp(std::min((angle - 4) / 20, (60 - angle) / 36), 0.f, 1.f);
        const float extra = std::copysign(10 * degree * t * t * (3 - 2 * t), turn);
        const float c = std::cos(extra), s = std::sin(extra);
        heading_ = {gaze.x * c + gaze.z * s, 0, gaze.z * c - gaze.x * s};
    }

    Quat Orientation() const {
        const Vec3 right{-heading_.z, 0, heading_.x};
        const auto forward = heading_ * run_ + Vec3{0, rise_, 0};
        return FromAxes(right, Cross(right, forward), forward * -1.f);
    }

private:
    Vec3 start_, heading_;
    float rise_, run_;
};

// The game uses the full frame when searching for a place. Keep the ray, but give it a
// horizontal right axis. At the poles use a fixed reference instead of the wrist's roll.
inline Pose LevelLadderAim(Pose ray) {
    const auto forward = Rotate(ray.orientation, {0, 0, -1});
    const auto reference = std::hypot(forward.x, forward.z) > .001f ? Vec3{0, 1, 0} : Vec3{0, 0, 1};
    auto right = Cross(forward, reference);
    right = right * (1.f / Length(right));
    ray.orientation = FromAxes(right, Cross(right, forward), forward * -1.f);
    return ray;
}

}  // namespace core
