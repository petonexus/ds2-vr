// The mark over a placement preview that is hard to see: a post in a ring, on the spot where the game would build.
#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

#include "core/panel_place.h"

namespace core {

// One binocular target on the headset ray. Its depth is fixed, not a claim about the surface hit.
inline PanelPlane LadderAimDot(const Pose& head) {
    return {{head.orientation, head.position + Rotate(head.orientation, {0, 0, -2})}, .04f, .04f};
}

inline constexpr float kMarkAspect = 0.5f;  // width over height of its picture
inline constexpr float kMarkFoot = 0.10f;   // of its height: how far the spot is above the lower edge

// Upright on the spot, with its front turned to the head, so both eyes see it at the depth of the place itself. Seen from
// steeply above it leans back as much as it needs to keep its length in view. It is a metre tall, and grows with the distance
// from where a metre would look small. None too near, too far, or straight below the eyes, where it has no side to turn to.
inline std::optional<PanelPlane> MarkPreview(const Pose& head, Vec3 spot) {
    constexpr float kUpright = 40 * std::numbers::pi_v<float> / 180;  // of elevation, before it leans
    const auto back = head.position - spot;
    const float distance = Length(back), level = std::hypot(back.x, back.z);
    if (!(distance >= .35f && distance <= 20.f && level >= .05f)) return {};
    const float elevation = std::atan2(back.y, level);
    const float lean = elevation - std::clamp(elevation, -kUpright, kUpright);
    const Vec3 toward{back.x / level, 0, back.z / level};
    const auto z = toward * std::cos(lean) + Vec3{0, std::sin(lean), 0};
    const auto x = Cross(Vec3{0, 1, 0}, toward), y = Cross(z, x);
    const float height = std::max(1.f, distance * .2f);
    return PanelPlane{{FromAxes(x, y, z), spot + y * ((.5f - kMarkFoot) * height)}, height * kMarkAspect, height};
}

}  // namespace core
