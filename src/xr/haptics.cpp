#include "xr/haptics.h"

#include <cmath>

namespace xr {
namespace {

XrHapticActionInfo ActionInfo(const HapticRequest& request) {
    XrHapticActionInfo info{XR_TYPE_HAPTIC_ACTION_INFO};
    info.action = request.action;
    info.subactionPath = request.hand_path;
    return info;
}

}  // namespace

HapticStatus ApplyHaptic(const InputApi& api, const HapticRequest& request, XrResult* result) {
    if (result != nullptr) *result = XR_SUCCESS;
    if (request.session == XR_NULL_HANDLE || request.action == XR_NULL_HANDLE || request.duration <= 0 ||
        !std::isfinite(request.amplitude) || request.amplitude <= 0.0f || request.amplitude > 1.0f ||
        !std::isfinite(request.frequency_hz) || request.frequency_hz < 0.0f) {
        return HapticStatus::InvalidInput;
    }
    XrHapticVibration vibration{XR_TYPE_HAPTIC_VIBRATION};
    vibration.duration = request.duration;
    vibration.frequency = request.frequency_hz;
    vibration.amplitude = request.amplitude;
    const XrHapticActionInfo info = ActionInfo(request);
    const XrResult applied =
        api.apply_haptic(request.session, &info, reinterpret_cast<const XrHapticBaseHeader*>(&vibration));
    if (result != nullptr) *result = applied;
    if (applied == XR_SESSION_NOT_FOCUSED) return HapticStatus::NotFocused;
    return XR_SUCCEEDED(applied) ? HapticStatus::Applied : HapticStatus::ApplyFailed;
}

HapticStatus StopHaptic(const InputApi& api, const HapticRequest& request, XrResult* result) {
    if (result != nullptr) *result = XR_SUCCESS;
    if (request.session == XR_NULL_HANDLE || request.action == XR_NULL_HANDLE) return HapticStatus::InvalidInput;
    const XrHapticActionInfo info = ActionInfo(request);
    const XrResult stopped = api.stop_haptic(request.session, &info);
    if (result != nullptr) *result = stopped;
    return XR_SUCCEEDED(stopped) ? HapticStatus::Stopped : HapticStatus::StopFailed;
}

const char* HapticStatusName(HapticStatus status) {
    switch (status) {
    case HapticStatus::Applied: return "applied";
    case HapticStatus::Stopped: return "stopped";
    case HapticStatus::InvalidInput: return "invalid_input";
    case HapticStatus::ApplyFailed: return "apply_failed";
    case HapticStatus::StopFailed: return "stop_failed";
    case HapticStatus::NotFocused: return "not_focused";
    }
    return "unknown";
}

}  // namespace xr
