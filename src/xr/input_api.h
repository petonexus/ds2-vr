// The OpenXR calls the controllers use, in one table: the loader's own functions in the mod, a fake in the unit tests.
#pragma once

#include <openxr/openxr.h>

namespace xr {

struct InputApi {
    PFN_xrCreateActionSet create_action_set;
    PFN_xrDestroyActionSet destroy_action_set;
    PFN_xrCreateAction create_action;
    PFN_xrStringToPath string_to_path;
    PFN_xrSuggestInteractionProfileBindings suggest_bindings;
    PFN_xrAttachSessionActionSets attach_action_sets;
    PFN_xrSyncActions sync_actions;
    PFN_xrGetActionStateBoolean get_boolean;
    PFN_xrGetActionStateFloat get_float;
    PFN_xrGetActionStateVector2f get_vector2;
    PFN_xrCreateActionSpace create_action_space;
    PFN_xrDestroySpace destroy_space;
    PFN_xrLocateSpace locate_space;
    PFN_xrApplyHapticFeedback apply_haptic;
    PFN_xrStopHapticFeedback stop_haptic;
};

inline InputApi LoaderInputApi() {
    return {
        .create_action_set = xrCreateActionSet,
        .destroy_action_set = xrDestroyActionSet,
        .create_action = xrCreateAction,
        .string_to_path = xrStringToPath,
        .suggest_bindings = xrSuggestInteractionProfileBindings,
        .attach_action_sets = xrAttachSessionActionSets,
        .sync_actions = xrSyncActions,
        .get_boolean = xrGetActionStateBoolean,
        .get_float = xrGetActionStateFloat,
        .get_vector2 = xrGetActionStateVector2f,
        .create_action_space = xrCreateActionSpace,
        .destroy_space = xrDestroySpace,
        .locate_space = xrLocateSpace,
        .apply_haptic = xrApplyHapticFeedback,
        .stop_haptic = xrStopHapticFeedback,
    };
}

}  // namespace xr
