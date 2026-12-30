// The action set: one action per input, the bindings of every controller profile, and the cleanup when a step fails.
#pragma once

#include <array>
#include <cstdint>

#include "xr/input_api.h"
#include "xr/touch_profile.h"

namespace xr {

enum class ActionStatus {
    Inactive,
    Ready,
    InvalidInput,
    CreateActionSetFailed,
    StringToPathFailed,
    CreateActionFailed,
    SuggestBindingsFailed,
};

struct ActionProfile {
    ActionStatus status = ActionStatus::Inactive;
    XrResult xr_result = XR_SUCCESS;
    XrActionSet action_set = XR_NULL_HANDLE;
    std::array<XrAction, kInputCount> actions{};  // indexed by Input
    PerHand<XrPath> hand_paths;                   // the subaction path of each hand
    std::uint32_t profiles_suggested = 0;         // how many controller profiles the runtime took
    bool index_suggested = false;                 // a pressure binding was accepted, not necessarily active
};

// Creates the set and an action for every Input, then suggests the bindings of every controller profile. A profile the
// runtime refuses is skipped; Ready needs at least one. Nothing created is left behind on any other result. Call it
// before the actions are attached to a session: the runtime ignores bindings suggested after that.
ActionStatus CreateActionProfile(const InputApi& api, XrInstance instance, ActionProfile* profile, bool allow_index = false);

// Destroying the set destroys its actions with it. Safe on a profile that was never created.
void DestroyActionProfile(const InputApi& api, ActionProfile* profile);

const char* ActionStatusName(ActionStatus status);

}  // namespace xr
