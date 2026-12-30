#include "xr/action_lifecycle.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace xr {
namespace {

ActionStatus Fail(const InputApi& api, ActionProfile* profile, ActionStatus status, XrResult result) {
    DestroyActionProfile(api, profile);
    profile->status = status;
    profile->xr_result = result;
    return status;
}

XrResult Suggest(const InputApi& api, XrInstance instance, const ActionProfile& profile,
                 const ControllerProfile& controller) {
    XrInteractionProfileSuggestedBinding info{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    XrResult result = api.string_to_path(instance, controller.path, &info.interactionProfile);
    std::vector<XrActionSuggestedBinding> suggested(controller.bindings.size());
    for (std::size_t index = 0; XR_SUCCEEDED(result) && index < suggested.size(); ++index) {
        const Binding& binding = controller.bindings[index];
        suggested[index].action = profile.actions[static_cast<std::size_t>(binding.input)];
        result = api.string_to_path(instance, binding.path, &suggested[index].binding);
    }
    if (XR_FAILED(result)) return result;
    info.countSuggestedBindings = static_cast<std::uint32_t>(suggested.size());
    info.suggestedBindings = suggested.data();
    return api.suggest_bindings(instance, &info);
}

}  // namespace

ActionStatus CreateActionProfile(const InputApi& api, XrInstance instance, ActionProfile* profile, bool allow_index) {
    if (profile == nullptr) return ActionStatus::InvalidInput;
    *profile = {};
    if (instance == XR_NULL_HANDLE) {
        profile->status = ActionStatus::InvalidInput;
        return profile->status;
    }

    XrActionSetCreateInfo set_info{XR_TYPE_ACTION_SET_CREATE_INFO};
    strcpy_s(set_info.actionSetName, "ds2vr_controllers");
    strcpy_s(set_info.localizedActionSetName, "DS2 VR controllers");
    XrResult result = api.create_action_set(instance, &set_info, &profile->action_set);
    if (XR_FAILED(result) || profile->action_set == XR_NULL_HANDLE) {
        profile->action_set = XR_NULL_HANDLE;  // a failed call leaves nothing to destroy
        return Fail(api, profile, ActionStatus::CreateActionSetFailed, result);
    }

    for (const Hand hand : kHands) {
        result = api.string_to_path(instance, HandPath(hand), &profile->hand_paths[hand]);
        if (XR_FAILED(result)) return Fail(api, profile, ActionStatus::StringToPathFailed, result);
    }
    const XrPath hands[2] = {profile->hand_paths.left, profile->hand_paths.right};

    const auto count = allow_index ? kInputCount : kStandardInputCount;
    for (std::size_t index = 0; index < count; ++index) {
        const InputInfo& info = InfoOf(static_cast<Input>(index));
        XrActionCreateInfo create{XR_TYPE_ACTION_CREATE_INFO};
        create.actionType = info.type;
        strcpy_s(create.actionName, info.name);
        strcpy_s(create.localizedActionName, info.label);
        create.countSubactionPaths = 2;
        create.subactionPaths = hands;
        result = api.create_action(profile->action_set, &create, &profile->actions[index]);
        if (XR_FAILED(result) || profile->actions[index] == XR_NULL_HANDLE) {
            profile->actions[index] = XR_NULL_HANDLE;
            return Fail(api, profile, ActionStatus::CreateActionFailed, result);
        }
    }

    // Every profile is suggested; the runtime picks the one that matches the controllers in use.
    XrResult refused = XR_ERROR_PATH_UNSUPPORTED;
    const auto profiles = ControllerProfiles(allow_index);
    for (const ControllerProfile& controller : profiles) {
        result = Suggest(api, instance, *profile, controller);
        if (XR_SUCCEEDED(result)) {
            ++profile->profiles_suggested;
            if (allow_index && std::ranges::any_of(controller.bindings, [](const Binding& binding) {
                    return binding.input == Input::TrackpadForce;
                })) profile->index_suggested = true;
        } else {
            refused = result;
        }
    }
    if (profile->profiles_suggested == 0) return Fail(api, profile, ActionStatus::SuggestBindingsFailed, refused);

    profile->status = ActionStatus::Ready;
    return profile->status;
}

void DestroyActionProfile(const InputApi& api, ActionProfile* profile) {
    if (profile == nullptr) return;
    if (profile->action_set != XR_NULL_HANDLE) api.destroy_action_set(profile->action_set);
    *profile = {};
}

const char* ActionStatusName(ActionStatus status) {
    switch (status) {
    case ActionStatus::Inactive: return "inactive";
    case ActionStatus::Ready: return "ready";
    case ActionStatus::InvalidInput: return "invalid_input";
    case ActionStatus::CreateActionSetFailed: return "create_action_set_failed";
    case ActionStatus::StringToPathFailed: return "string_to_path_failed";
    case ActionStatus::CreateActionFailed: return "create_action_failed";
    case ActionStatus::SuggestBindingsFailed: return "suggest_bindings_failed";
    }
    return "unknown";
}

}  // namespace xr
