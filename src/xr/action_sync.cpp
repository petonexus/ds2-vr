#include "xr/action_sync.h"

#include <algorithm>
#include <cmath>

namespace xr {
namespace {


// Reads the inputs of one hand. Each read says whether it worked; a value is zero while its action is inactive.
class HandReader {
public:
    HandReader(const InputApi& api, XrSession session, const ActionProfile& profile, Hand hand, XrResult* result)
        : api_(api), session_(session), profile_(profile), hand_(hand), result_(result) {}

    bool any_active() const { return any_active_; }

    bool Float(Input input, float* value, float previous, float& lost_pressure, bool* inactive = nullptr) {
        XrActionStateFloat raw{XR_TYPE_ACTION_STATE_FLOAT};
        const XrActionStateGetInfo info = Info(input);
        if (XR_FAILED(*result_ = api_.get_float(session_, &info, &raw)) ||
            (raw.isActive && !std::isfinite(raw.currentState))) {
            return false;
        }
        if (inactive) *inactive = raw.isActive != XR_TRUE;
        if (!raw.isActive) lost_pressure = std::max(lost_pressure, previous);
        *value = Note(raw.isActive) ? std::clamp(raw.currentState, 0.0f, 1.0f) : 0.0f;
        return true;
    }

    bool Vector(Input input, float* x, float* y, bool& inactive) {
        XrActionStateVector2f raw{XR_TYPE_ACTION_STATE_VECTOR2F};
        const XrActionStateGetInfo info = Info(input);
        if (XR_FAILED(*result_ = api_.get_vector2(session_, &info, &raw)) ||
            (raw.isActive && !(std::isfinite(raw.currentState.x) && std::isfinite(raw.currentState.y)))) {
            return false;
        }
        const bool active = Note(raw.isActive);
        inactive = !active;
        *x = active ? std::clamp(raw.currentState.x, -1.0f, 1.0f) : 0.0f;
        *y = active ? std::clamp(raw.currentState.y, -1.0f, 1.0f) : 0.0f;
        return true;
    }

    bool Boolean(Input input, bool* value, bool* inactive = nullptr) {
        XrActionStateBoolean raw{XR_TYPE_ACTION_STATE_BOOLEAN};
        const XrActionStateGetInfo info = Info(input);
        if (XR_FAILED(*result_ = api_.get_boolean(session_, &info, &raw))) return false;
        *value = Note(raw.isActive) && raw.currentState == XR_TRUE;
        if (inactive) *inactive = raw.isActive != XR_TRUE;
        return true;
    }

private:
    XrActionStateGetInfo Info(Input input) const {
        XrActionStateGetInfo info{XR_TYPE_ACTION_STATE_GET_INFO};
        info.action = profile_.actions[static_cast<std::size_t>(input)];
        info.subactionPath = profile_.hand_paths[hand_];
        return info;
    }
    bool Note(XrBool32 active) {
        any_active_ = any_active_ || active == XR_TRUE;
        return active == XR_TRUE;
    }

    const InputApi& api_;
    XrSession session_;
    const ActionProfile& profile_;
    Hand hand_;
    XrResult* result_;
    bool any_active_ = false;
};

// A worn stick does not come back to zero: with the thumb off it, the maintainer's left one said 0.10 to 0.25 for a quarter of a
// session. Without a thumb, that little is no push. A longer way is kept, in case the controller misses the touch.
constexpr float kWorn = 0.3f;

void RestUntouched(HandInput* hand) {
    if (hand->thumb_known && !hand->thumb_touch && std::hypot(hand->stick_x, hand->stick_y) < kWorn) hand->stick_x = hand->stick_y = 0;
}

bool ReadHand(HandReader& read, const HandInput& previous, HandInput* out, bool index) {
    HandInput next;
    if (!read.Float(Input::Trigger, &next.trigger, previous.trigger, next.lost_trigger, &next.trigger_inactive) ||
        !read.Float(Input::Squeeze, &next.squeeze, previous.squeeze, next.lost_squeeze, &next.squeeze_inactive) ||
        !read.Vector(Input::Thumbstick, &next.stick_x, &next.stick_y, next.stick_inactive) ||
        !read.Boolean(Input::ThumbstickClick, &next.stick_click, &next.click_inactive) ||
        !read.Boolean(Input::PrimaryButton, &next.primary, &next.primary_inactive) ||
        !read.Boolean(Input::SecondaryButton, &next.secondary, &next.secondary_inactive) ||
        !read.Boolean(Input::MenuButton, &next.menu, &next.menu_inactive) || !read.Boolean(Input::ThumbTouch, &next.thumb_touch)) {
        return false;
    }
    next.lost_pressure = std::max(next.lost_trigger, next.lost_squeeze);
    if (index) {
        float force = 0, ignored = 0;
        if (!read.Float(Input::TrackpadForce, &force, 0, ignored, &next.trackpad_inactive)) return false;
        next.trackpad_click = force >= (previous.trackpad_click ? .35f : .65f);
        // An emulation change while a strip or Menu is down is an interruption, never a tap.
        if ((previous.trackpad_click && next.trackpad_inactive) ||
            (previous.menu && previous.trackpad_inactive && !next.trackpad_inactive)) {
            next.menu = next.trackpad_click = false;
            next.menu_inactive = next.trackpad_inactive = true;
        }
    }
    next.active = read.any_active();
    next.thumb_known = next.active && (previous.thumb_known || next.thumb_touch);
    RestUntouched(&next);
    *out = next;
    return true;
}

}  // namespace

SyncStatus AttachActions(const InputApi& api, XrSession session, const ActionProfile& profile, ActionSession* state) {
    if (state == nullptr || session == XR_NULL_HANDLE || profile.status != ActionStatus::Ready ||
        profile.action_set == XR_NULL_HANDLE) {
        return SyncStatus::InvalidInput;
    }
    if (state->attached) return state->session == session ? SyncStatus::Attached : SyncStatus::InvalidState;
    XrSessionActionSetsAttachInfo info{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    info.countActionSets = 1;
    info.actionSets = &profile.action_set;
    state->xr_result = api.attach_action_sets(session, &info);
    if (XR_FAILED(state->xr_result)) {
        state->status = SyncStatus::AttachFailed;
        return state->status;
    }
    state->session = session;
    state->attached = true;
    state->status = SyncStatus::Attached;
    return state->status;
}

SyncStatus SyncInput(const InputApi& api, const ActionProfile& profile, ActionSession* state) {
    if (state == nullptr || !state->attached || state->session == XR_NULL_HANDLE ||
        profile.status != ActionStatus::Ready) {
        return SyncStatus::InvalidInput;
    }
    const XrActiveActionSet active{profile.action_set, XR_NULL_PATH};
    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets = 1;
    sync.activeActionSets = &active;
    state->sync_result = api.sync_actions(state->session, &sync);
    if (XR_FAILED(state->xr_result = state->sync_result)) {
        state->status = SyncStatus::SyncFailed;
        return state->status;
    }
    PerHand<HandInput> next;
    for (const Hand hand : kHands) {
        HandReader read(api, state->session, profile, hand, &state->xr_result);
        if (!ReadHand(read, state->input[hand], &next[hand], profile.index_suggested)) {
            state->status = SyncStatus::ReadFailed;
            return state->status;
        }
    }
    state->input = next;
    state->status = SyncStatus::SyncComplete;
    return state->status;
}

const char* SyncStatusName(SyncStatus status) {
    switch (status) {
    case SyncStatus::Inactive: return "inactive";
    case SyncStatus::Attached: return "attached";
    case SyncStatus::SyncComplete: return "sync_complete";
    case SyncStatus::InvalidInput: return "invalid_input";
    case SyncStatus::AttachFailed: return "attach_failed";
    case SyncStatus::SyncFailed: return "sync_failed";
    case SyncStatus::ReadFailed: return "read_failed";
    case SyncStatus::InvalidState: return "invalid_state";
    }
    return "unknown";
}

}  // namespace xr
