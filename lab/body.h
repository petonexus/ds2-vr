// The lab's first-person torso and arms, driven by the same OpenXR frame that supplies the eyes.
#pragma once

#include "core/body.h"
#include "core/eyes.h"
#include "scene.h"
#include "xr/touch_input.h"

namespace lab {

class BodyView {
public:
    core::EyePair Frame(const xr::StereoFrame& frame, const xr::ControllerFrame& controllers, std::vector<Box>& boxes);
    const core::BodyPose& pose() const { return pose_; }

private:
    core::Body body_;
    core::BodyPose pose_;
};

}  // namespace lab
