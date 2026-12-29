// Where each controller is: the grip and aim spaces of both hands, and their poses in a base space.
#pragma once

#include "core/pose.h"
#include "xr/action_lifecycle.h"

namespace xr {

enum class SpaceStatus { Inactive, Ready, InvalidInput, CreateFailed };

struct HandSpaces {
    SpaceStatus status = SpaceStatus::Inactive;
    XrResult xr_result = XR_SUCCESS;
    PerHand<XrSpace> grip;
    PerHand<XrSpace> aim;
};

// Create them after the profile's actions are attached to the session.
SpaceStatus CreateHandSpaces(const InputApi& api, XrSession session, const ActionProfile& profile, HandSpaces* spaces);

// Safe on spaces that were never created.
void DestroyHandSpaces(const InputApi& api, HandSpaces* spaces);

struct HandPose {
    bool valid = false;    // the runtime knows where the controller is (it may be a guess while tracking is lost)
    bool tracked = false;  // and it is tracking it now
    core::Pose pose;       // in the base space, metres and OpenXR axes; only meaningful when valid
};

struct ControllerPoses {
    HandPose grip;  // where the hand holds the controller; draw the hand and what it holds here
    HandPose aim;   // along the way the controller points
};

// Locates every space at one display time. A pose that is not finite is not valid. On a failed call every pose is
// cleared and the result is the runtime's.
XrResult LocateHands(const InputApi& api, const HandSpaces& spaces, XrSpace base_space, XrTime display_time,
                     PerHand<ControllerPoses>* poses);

// Valid: orientation and position are valid and finite. Tracked: valid, and both are tracked, not guessed.
HandPose ToHandPose(const XrSpaceLocation& location);

}  // namespace xr
