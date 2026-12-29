// The headset and both hands of one frame, centred on where the player started looking.
#pragma once

#include <cmath>

#include "core/grip_sample.h"
#include "core/head_sample.h"
#include "xr/convert.h"
#include "xr/session.h"
#include "xr/touch_input.h"

namespace xr {

inline bool Tracked(const StereoFrame& frame, bool position) {
    constexpr auto turned = XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT;
    constexpr auto placed = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_POSITION_TRACKED_BIT;
    const auto required = turned | (position ? placed : 0);
    return (frame.view_flags & required) == required;
}

// Position and orientation come from the same predicted views.
inline core::HeadSample SampleHeadFrame(core::HeadCenter& center, const StereoFrame& frame, bool focused,
                                        const core::EyePair& eyes) {
    auto sample = center.Sample(frame.view_tick, focused && Tracked(frame, center.position_enabled()), eyes, frame.ReferenceEpoch());
    sample.serial = frame.view_serial;
    return sample;
}

// A thumb on the stick or on a button is down, also where the controller cannot feel a touch.
inline core::HandCurl CurlFromInput(const HandInput& input) {
    constexpr float kStickMoved = 0.2f;
    const bool thumb = input.thumb_touch || input.primary || input.secondary || input.stick_click ||
                       std::hypot(input.stick_x, input.stick_y) > kStickMoved;
    return {input.trigger, input.squeeze, thumb ? 1.0f : 0.0f};
}

inline core::GripSample SampleGripFrame(core::GripCenter& center, const StereoFrame& frame,
                                        const ControllerFrame& controllers, const core::EyePair& eyes) {
    const auto held = [](const HandPose& grip) {
        return grip.valid && grip.tracked ? std::optional(grip.pose) : std::nullopt;
    };
    auto sample = center.Sample(frame.view_tick, controllers.focused && Tracked(frame, true), eyes, frame.ReferenceEpoch(),
                                {held(controllers.pose.left.grip), held(controllers.pose.right.grip)},
                                held(controllers.pose.right.aim));
    sample.curls = {CurlFromInput(controllers.input.left), CurlFromInput(controllers.input.right)};
    return sample;
}

}  // namespace xr
