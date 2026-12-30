#pragma once

#include <cmath>

#include "core/pose.h"

namespace core {

// Stored in fit.json. The original controls are also the fallback for profiles without this key.
enum class LadderPlacement { Immersive = 0, Stabilized = 1, Head = 2 };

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
