// When the gun in the right hand may decide where its bullets go. The gun follows the tracked hand, so its barrel is where the
// hand points; but a hand that is lost, or arms that a menu or a cutscene took back, leave the game's own aim.
#pragma once

#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

inline constexpr std::uint64_t kGunHandFreshMs = 100;  // a hand felt longer ago than this is no longer where the gun is

// `felt_at` is when the tracked hands last posed the body. A clock a little behind it still counts as fresh.
constexpr bool GunFollowsHand(std::uint64_t now, std::uint64_t felt_at, bool right_tracked) {
    return right_tracked && now <= felt_at + kGunHandFreshMs;
}

// The native muzzle, expressed in the matching right controller's local axes.
struct BarrelLine {
    Vec3 origin, forward;
};

// Ahead of the hand: along its knuckles, or along its thumb for a heavy gun that hangs from the fist. Anything else belongs
// to another pose.
inline bool PointsAhead(Vec3 forward) { return forward.y < 0 || forward.z < -.5f; }

// Place the binocular cue on the forward half-line from the muzzle. Keep its existing
// distance from the controller, including under wrist roll. The head only faces the marker.
inline std::optional<Pose> GunSight(const Pose& head, const Pose& right, std::optional<BarrelLine> barrel = {}) {
    constexpr float distance = 15;
    const auto unit = [](Quat q) { return std::abs(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w - 1) < 0.001f; };
    if (!unit(right.orientation) || !unit(head.orientation)) return {};
    // Legacy direction for a gun whose current muzzle transform is unavailable.
    Vec3 local = Vec3{0.0311f, -0.99026f, 0.13572f} * distance;
    if (barrel) {
        const auto& [origin, forward] = *barrel;
        const auto length = Length(forward);
        const auto room = distance * distance - Dot(origin, origin);
        if (!(room > 0 && std::abs(length - 1) < .003f && PointsAhead(forward))) return {};
        const auto direction = forward * (1 / length);
        const auto along = Dot(origin, direction);
        local = origin + direction * (std::sqrt(along * along + room) - along);
    }
    const auto point = right.position + Rotate(right.orientation, local);
    const auto ray = point - head.position;
    if (!std::isfinite(Length(ray)) || Dot(ray, Rotate(head.orientation, {0, 0, -1})) <= 0) return {};
    return Pose{head.orientation, point};
}

}  // namespace core
