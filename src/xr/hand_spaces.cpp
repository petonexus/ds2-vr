#include "xr/hand_spaces.h"

#include <cmath>
#include <utility>

#include "xr/convert.h"

namespace xr {
namespace {

bool Finite(const XrPosef& pose) {
    return std::isfinite(pose.orientation.x) && std::isfinite(pose.orientation.y) &&
           std::isfinite(pose.orientation.z) && std::isfinite(pose.orientation.w) && std::isfinite(pose.position.x) &&
           std::isfinite(pose.position.y) && std::isfinite(pose.position.z);
}

XrResult CreateSpace(const InputApi& api, XrSession session, XrAction action, XrPath hand, XrSpace* space) {
    XrActionSpaceCreateInfo info{XR_TYPE_ACTION_SPACE_CREATE_INFO};
    info.action = action;
    info.subactionPath = hand;
    info.poseInActionSpace.orientation.w = 1.0f;
    const XrResult result = api.create_action_space(session, &info, space);
    if (XR_FAILED(result)) *space = XR_NULL_HANDLE;  // a failed call leaves nothing to destroy
    return result;
}

}  // namespace

SpaceStatus CreateHandSpaces(const InputApi& api, XrSession session, const ActionProfile& profile, HandSpaces* spaces) {
    if (spaces == nullptr) return SpaceStatus::InvalidInput;
    *spaces = {};
    if (session == XR_NULL_HANDLE || profile.status != ActionStatus::Ready) {
        spaces->status = SpaceStatus::InvalidInput;
        return spaces->status;
    }
    const XrAction grip = profile.actions[static_cast<std::size_t>(Input::GripPose)];
    const XrAction aim = profile.actions[static_cast<std::size_t>(Input::AimPose)];
    for (const Hand hand : kHands) {
        const XrPath path = profile.hand_paths[hand];
        XrResult result = CreateSpace(api, session, grip, path, &spaces->grip[hand]);
        if (XR_SUCCEEDED(result)) result = CreateSpace(api, session, aim, path, &spaces->aim[hand]);
        if (XR_FAILED(result)) {
            DestroyHandSpaces(api, spaces);
            spaces->status = SpaceStatus::CreateFailed;
            spaces->xr_result = result;
            return spaces->status;
        }
    }
    spaces->status = SpaceStatus::Ready;
    return spaces->status;
}

void DestroyHandSpaces(const InputApi& api, HandSpaces* spaces) {
    if (spaces == nullptr) return;
    for (const Hand hand : kHands) {
        if (spaces->aim[hand] != XR_NULL_HANDLE) api.destroy_space(spaces->aim[hand]);
        if (spaces->grip[hand] != XR_NULL_HANDLE) api.destroy_space(spaces->grip[hand]);
    }
    *spaces = {};
}

HandPose ToHandPose(const XrSpaceLocation& location) {
    constexpr XrSpaceLocationFlags kValid =
        XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT;
    constexpr XrSpaceLocationFlags kTracked =
        XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
    HandPose out;
    out.valid = (location.locationFlags & kValid) == kValid && Finite(location.pose);
    out.tracked = out.valid && (location.locationFlags & kTracked) == kTracked;
    if (out.valid) out.pose = ToCore(location.pose);
    return out;
}

XrResult LocateHands(const InputApi& api, const HandSpaces& spaces, XrSpace base_space, XrTime display_time,
                     PerHand<ControllerPoses>* poses) {
    if (poses == nullptr) return XR_ERROR_VALIDATION_FAILURE;
    *poses = {};
    if (spaces.status != SpaceStatus::Ready || base_space == XR_NULL_HANDLE || display_time <= 0) {
        return XR_ERROR_VALIDATION_FAILURE;
    }
    PerHand<ControllerPoses> located;
    for (const Hand hand : kHands) {
        const std::pair<XrSpace, HandPose*> targets[2] = {{spaces.grip[hand], &located[hand].grip},
                                                           {spaces.aim[hand], &located[hand].aim}};
        for (const auto& [space, target] : targets) {
            XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
            const XrResult result = api.locate_space(space, base_space, display_time, &location);
            if (XR_FAILED(result)) return result;
            *target = ToHandPose(location);
        }
    }
    *poses = located;
    return XR_SUCCESS;
}

}  // namespace xr
