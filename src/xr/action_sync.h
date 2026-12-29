// Attaches the action set to a session and reads what the player is pressing, once per frame.
#pragma once

#include "xr/action_lifecycle.h"

namespace xr {

// One controller's buttons and sticks. Everything is zero when the runtime gives no input for it.
struct HandInput {
    bool active = false;  // the runtime reports at least one input of this controller: it is on and has focus
    float trigger = 0;
    float squeeze = 0;
    float stick_x = 0;
    float stick_y = 0;
    bool stick_click = false;
    bool primary = false;    // A or X
    bool secondary = false;  // B or Y
    bool menu = false;
    bool thumb_touch = false;
    bool thumb_known = false;  // this controller has reported a touch before, so no touch means no thumb
    // A false value can also mean that the binding disappeared while other inputs remained active.
    bool primary_inactive = false, secondary_inactive = false, click_inactive = false;
    bool squeeze_inactive = false, menu_inactive = false;
    float lost_pressure = 0;  // last pressure of a trigger or grip whose binding just disappeared
    bool trigger_inactive = false;
    bool stick_inactive = false;
};

enum class SyncStatus {
    Inactive,
    Attached,
    SyncComplete,
    InvalidInput,
    AttachFailed,
    SyncFailed,
    ReadFailed,
    InvalidState,
};

struct ActionSession {
    SyncStatus status = SyncStatus::Inactive;
    XrResult xr_result = XR_SUCCESS;
    // The raw xrSyncActions result. XR_SESSION_NOT_FOCUSED is a success code that leaves every action inactive, so it
    // stays visible apart from the reads.
    XrResult sync_result = XR_SUCCESS;
    XrSession session = XR_NULL_HANDLE;
    bool attached = false;
    PerHand<HandInput> input;
};

// Attaches the profile's set to a session, once. The session's end destroys the attachment; nothing here undoes it.
SyncStatus AttachActions(const InputApi& api, XrSession session, const ActionProfile& profile, ActionSession* state);

// Syncs and reads both hands. Values a little outside 0..1 or -1..1 are brought back to the end of the range, so a
// controller that overshoots does not lose the player both hands. A failed read, or a value that is not a number,
// leaves the previous input untouched.
SyncStatus SyncInput(const InputApi& api, const ActionProfile& profile, ActionSession* state);

const char* SyncStatusName(SyncStatus status);

}  // namespace xr
