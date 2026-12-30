#pragma once

#include <algorithm>
#include <cmath>

#include "core/head_sample.h"

namespace core {

// Stored in fit.json. The original controls are also the fallback for profiles without this key.
enum class LadderPlacement { Immersive = 0, Stabilized = 1, Head = 2 };

// Looking up to check the top must not shorten the horizontal reach of the placement ray.
// Take the slope once per pull. The origin still follows the eyes and the player can turn.
class LadderSight {
public:
    explicit LadderSight(Quat head) : heading_(HeadForward(head)) {
        rise_ = std::clamp(Rotate(head, {0, 0, -1}).y, -1.f, 0.f);
        run_ = std::sqrt(1.f - rise_ * rise_);
    }

    void Turn(Quat head) {
        const auto forward = Rotate(head, {0, 0, -1});
        // At the zenith a tiny movement can reverse the apparent heading.
        if (std::hypot(forward.x, forward.z) > .1f && Rotate(head, {0, 1, 0}).y > 0)
            heading_ = HeadForward(head);
    }

    Quat Orientation() const {
        const Vec3 right{-heading_.z, 0, heading_.x};
        const auto forward = heading_ * run_ + Vec3{0, rise_, 0};
        return FromAxes(right, Cross(right, forward), forward * -1.f);
    }

private:
    Vec3 heading_;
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
