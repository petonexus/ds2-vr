// One vibration pulse on one controller.
#pragma once

#include "xr/input_api.h"

namespace xr {

enum class HapticStatus {
    Applied,
    Stopped,
    InvalidInput,
    ApplyFailed,
    StopFailed,
    NotFocused,  // XR_SESSION_NOT_FOCUSED is a success code: the runtime took the call and made no vibration
};

struct HapticRequest {
    XrSession session = XR_NULL_HANDLE;
    XrAction action = XR_NULL_HANDLE;
    XrPath hand_path = XR_NULL_PATH;  // the controller to vibrate
    XrDuration duration = 100'000'000;  // 100 ms
    float frequency_hz = 0.0f;          // 0: the runtime picks
    float amplitude = 0.5f;             // above 0, up to 1
};

// A failure is for the log: it must never end the session.
HapticStatus ApplyHaptic(const InputApi& api, const HapticRequest& request, XrResult* result);
HapticStatus StopHaptic(const InputApi& api, const HapticRequest& request, XrResult* result);

const char* HapticStatusName(HapticStatus status);

}  // namespace xr
