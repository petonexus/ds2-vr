// OpenXR poses as core poses. Axes and units are the same.
#pragma once

#include <openxr/openxr.h>

#include <array>

#include "core/eyes.h"

namespace xr {

inline core::Pose ToCore(const XrPosef& pose) {
    return {{pose.orientation.x, pose.orientation.y, pose.orientation.z, pose.orientation.w},
            {pose.position.x, pose.position.y, pose.position.z}};
}

inline XrPosef ToXr(const core::Pose& pose) {
    return {{pose.orientation.x, pose.orientation.y, pose.orientation.z, pose.orientation.w},
            {pose.position.x, pose.position.y, pose.position.z}};
}

inline core::EyePair ToEyes(const std::array<XrView, 2>& views) { return {ToCore(views[0].pose), ToCore(views[1].pose)}; }

}  // namespace xr
