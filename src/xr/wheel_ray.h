// The ray of the right hand on the wheel of items: where it points, and the line of light that shows it.
#pragma once

#include <array>
#include <optional>

#include "core/panel_place.h"
#include "core/pose.h"
#include "xr/touch_input.h"

namespace xr {

// Where the ray of the right hand meets the wheel, from its middle: x to the right and y down, with its rim at 1. The ray is followed
// a little past the rim.
using WheelPoint = std::array<float, 2>;
inline std::optional<WheelPoint> RayOnWheel(const std::optional<core::Pose>& wheel, const ControllerFrame& frame, float size) {
    const auto& aim = frame.pose.right.aim;
    constexpr float kWide = 1.4f;
    const auto at = wheel && aim.valid && aim.tracked ? core::PointOn({*wheel, size * kWide, size * kWide}, aim.pose, 2, 2) : std::nullopt;
    return at ? std::optional(WheelPoint{(at->x - 1) * kWide, (at->y - 1) * kWide}) : std::nullopt;
}

// The plane that the picture of the line lies on (render/ray_strip.h): thin, its top at the wheel, and turned about the line so that it shows its
// front to the eyes. `point` is from the middle of the wheel, with its rim at 1 (RayOnWheel). None for a hand at the wheel itself, or for
// eyes that look right along the line.
inline std::optional<core::PanelPlane> LayWheelRay(const core::PanelPlane& wheel, core::Vec3 hand, WheelPoint point, core::Vec3 head) {
    constexpr float kFromHand = .06f, kWide = .005f, kLeast = .05f;  // metres. The controller hides the first of them
    const auto end = core::PlaceOn(wheel, point[0] + 1, point[1] + 1, 2, 2), way = end - hand;
    const float reach = core::Length(way);
    if (!(reach > kFromHand + kLeast)) return std::nullopt;
    const auto along = way * (1 / reach), from = hand + along * kFromHand, middle = (from + end) * .5f;
    const auto eyes = head - middle, front = eyes - along * core::Dot(eyes, along);
    const float side = core::Length(front);
    if (!(side > .02f)) return std::nullopt;
    const auto z = front * (1 / side);
    return core::PanelPlane{{core::FromAxes(core::Cross(along, z), along, z), middle}, kWide, reach - kFromHand};
}

}  // namespace xr
