// A pretend OpenXR for the controller code: it answers what a test sets, keeps the order of the calls, and refuses what a
// real runtime refuses (a binding after the attach, a read before it, a subaction path the action never declared).
// One world per test program.
#pragma once

#include <openxr/openxr.h>

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "xr/input_api.h"

namespace fake {

template <typename Handle>
Handle HandleFrom(std::uintptr_t value) {
    return reinterpret_cast<Handle>(value);
}
template <typename Handle>
std::uintptr_t ValueOf(Handle handle) {
    return reinterpret_cast<std::uintptr_t>(handle);
}

inline void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        std::exit(1);
    }
}

struct Action {
    std::string name;
    XrActionType type;
    std::vector<std::string> subactions;
};

struct Suggestion {
    std::string profile;
    std::vector<std::pair<std::string, std::string>> bindings;  // action name, input path
};

using Key = std::pair<std::string, std::string>;  // action name, hand path

struct World {
    // What a test sets.
    std::uint32_t fail_create_action = 0;  // the call with this number (from 1) fails
    std::uint32_t fail_create_space = 0;
    std::set<std::string> refused_profiles;
    std::string fail_path;  // the runtime cannot make this path
    XrResult attach_result = XR_SUCCESS;
    XrResult sync_result = XR_SUCCESS;
    XrResult get_result = XR_SUCCESS;
    XrResult locate_result = XR_SUCCESS;
    XrResult haptic_result = XR_SUCCESS;
    std::set<std::string> no_controller;  // hand paths that read inactive
    std::map<Key, float> floats;
    std::map<Key, XrVector2f> vectors;
    std::map<Key, bool> booleans;
    std::set<Key> unbound;
    std::map<Key, XrSpaceLocation> locations;  // missing: valid and tracked, at the origin

    // What the code did.
    std::vector<std::string> calls;
    std::vector<std::string> paths;
    std::vector<Action> actions;
    std::vector<Key> spaces;  // the action and hand each space follows
    std::vector<Suggestion> suggestions;
    bool attached = false;
    XrHapticVibration last_vibration{XR_TYPE_HAPTIC_VIBRATION};
    std::string last_haptic_hand;

    std::size_t Count(const std::string& call) const {
        std::size_t count = 0;
        for (const std::string& seen : calls) count += seen == call;
        return count;
    }
    std::size_t CountPrefix(const std::string& prefix) const {
        std::size_t count = 0;
        for (const std::string& seen : calls) count += seen.rfind(prefix, 0) == 0;
        return count;
    }
};

inline World world;
inline void Reset() { world = World{}; }

inline std::string PathText(XrPath path) {
    return path == XR_NULL_PATH ? "" : world.paths[static_cast<std::size_t>(path) - 1];
}

inline XrSpaceLocation Valid(float x, float y, float z) {
    XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
    location.locationFlags = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_POSITION_VALID_BIT |
                             XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT | XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
    location.pose.orientation.w = 1.0f;
    location.pose.position = {x, y, z};
    return location;
}

inline const Action* ActionOf(XrAction handle) {
    const std::uintptr_t index = ValueOf(handle);
    return index >= 1 && index <= world.actions.size() ? &world.actions[index - 1] : nullptr;
}

inline XrResult XRAPI_PTR CreateSet(XrInstance, const XrActionSetCreateInfo* info, XrActionSet* set) {
    world.calls.push_back("create_set");
    if (info->actionSetName[0] == '\0' || info->localizedActionSetName[0] == '\0') return XR_ERROR_NAME_INVALID;
    *set = HandleFrom<XrActionSet>(1);
    return XR_SUCCESS;
}

inline XrResult XRAPI_PTR DestroySet(XrActionSet) {
    world.calls.push_back("destroy_set");
    return XR_SUCCESS;
}

inline XrResult XRAPI_PTR CreateAction(XrActionSet set, const XrActionCreateInfo* info, XrAction* action) {
    world.calls.push_back(std::string("create_action:") + info->actionName);
    if (world.CountPrefix("create_action:") == world.fail_create_action) return XR_ERROR_RUNTIME_FAILURE;
    if (set == XR_NULL_HANDLE) return XR_ERROR_HANDLE_INVALID;
    if (world.attached) return XR_ERROR_ACTIONSETS_ALREADY_ATTACHED;
    if (info->actionName[0] == '\0' || info->localizedActionName[0] == '\0') return XR_ERROR_NAME_INVALID;
    for (const Action& existing : world.actions) {
        if (existing.name == info->actionName) return XR_ERROR_NAME_DUPLICATED;
    }
    Action created{info->actionName, info->actionType, {}};
    for (std::uint32_t i = 0; i < info->countSubactionPaths; ++i) {
        created.subactions.push_back(PathText(info->subactionPaths[i]));
    }
    world.actions.push_back(created);
    *action = HandleFrom<XrAction>(world.actions.size());
    return XR_SUCCESS;
}

inline XrResult XRAPI_PTR StringToPath(XrInstance, const char* text, XrPath* path) {
    world.calls.push_back(std::string("path:") + text);
    if (text[0] != '/') return XR_ERROR_PATH_FORMAT_INVALID;
    if (world.fail_path == text) return XR_ERROR_PATH_UNSUPPORTED;
    for (std::size_t i = 0; i < world.paths.size(); ++i) {
        if (world.paths[i] == text) {
            *path = i + 1;
            return XR_SUCCESS;
        }
    }
    world.paths.push_back(text);
    *path = world.paths.size();
    return XR_SUCCESS;
}

inline XrResult XRAPI_PTR Suggest(XrInstance, const XrInteractionProfileSuggestedBinding* info) {
    const std::string profile = PathText(info->interactionProfile);
    world.calls.push_back("suggest:" + profile);
    if (world.attached) return XR_ERROR_ACTIONSETS_ALREADY_ATTACHED;
    if (world.refused_profiles.count(profile) != 0) return XR_ERROR_PATH_UNSUPPORTED;
    Suggestion suggestion{profile, {}};
    for (std::uint32_t i = 0; i < info->countSuggestedBindings; ++i) {
        const Action* action = ActionOf(info->suggestedBindings[i].action);
        if (action == nullptr) return XR_ERROR_HANDLE_INVALID;
        suggestion.bindings.emplace_back(action->name, PathText(info->suggestedBindings[i].binding));
    }
    world.suggestions.push_back(suggestion);
    return XR_SUCCESS;
}

inline XrResult XRAPI_PTR Attach(XrSession, const XrSessionActionSetsAttachInfo* info) {
    world.calls.push_back("attach");
    if (info->countActionSets != 1 || world.attached) return XR_ERROR_VALIDATION_FAILURE;
    if (XR_FAILED(world.attach_result)) return world.attach_result;
    world.attached = true;
    return XR_SUCCESS;
}

inline XrResult XRAPI_PTR Sync(XrSession, const XrActionsSyncInfo* info) {
    world.calls.push_back("sync");
    if (!world.attached) return XR_ERROR_ACTIONSET_NOT_ATTACHED;
    if (info->countActiveActionSets != 1) return XR_ERROR_VALIDATION_FAILURE;
    return world.sync_result;
}

// The common start of every read: the action, the hand, and whether the controller is there.
inline XrResult Read(const XrActionStateGetInfo* info, XrActionType type, Key* key, bool* active) {
    if (!world.attached) return XR_ERROR_ACTIONSET_NOT_ATTACHED;
    if (XR_FAILED(world.get_result)) return world.get_result;
    const Action* action = ActionOf(info->action);
    if (action == nullptr) return XR_ERROR_HANDLE_INVALID;
    if (action->type != type) return XR_ERROR_ACTION_TYPE_MISMATCH;
    const std::string hand = PathText(info->subactionPath);
    bool declared = false;
    for (const std::string& subaction : action->subactions) declared = declared || subaction == hand;
    if (!declared) return XR_ERROR_PATH_UNSUPPORTED;
    *key = {action->name, hand};
    *active = !world.unbound.contains(*key) && world.no_controller.count(hand) == 0 && world.sync_result == XR_SUCCESS;
    return XR_SUCCESS;
}

inline XrResult XRAPI_PTR GetBoolean(XrSession, const XrActionStateGetInfo* info, XrActionStateBoolean* state) {
    Key key;
    bool active = false;
    const XrResult result = Read(info, XR_ACTION_TYPE_BOOLEAN_INPUT, &key, &active);
    if (XR_FAILED(result)) return result;
    state->isActive = active ? XR_TRUE : XR_FALSE;
    state->currentState = world.booleans[key] ? XR_TRUE : XR_FALSE;
    return XR_SUCCESS;
}

inline XrResult XRAPI_PTR GetFloat(XrSession, const XrActionStateGetInfo* info, XrActionStateFloat* state) {
    Key key;
    bool active = false;
    const XrResult result = Read(info, XR_ACTION_TYPE_FLOAT_INPUT, &key, &active);
    if (XR_FAILED(result)) return result;
    state->isActive = active ? XR_TRUE : XR_FALSE;
    state->currentState = world.floats[key];
    return XR_SUCCESS;
}

inline XrResult XRAPI_PTR GetVector2(XrSession, const XrActionStateGetInfo* info, XrActionStateVector2f* state) {
    Key key;
    bool active = false;
    const XrResult result = Read(info, XR_ACTION_TYPE_VECTOR2F_INPUT, &key, &active);
    if (XR_FAILED(result)) return result;
    state->isActive = active ? XR_TRUE : XR_FALSE;
    state->currentState = world.vectors[key];
    return XR_SUCCESS;
}

inline XrResult XRAPI_PTR CreateSpace(XrSession, const XrActionSpaceCreateInfo* info, XrSpace* space) {
    world.calls.push_back("create_space");
    if (world.Count("create_space") == world.fail_create_space) return XR_ERROR_RUNTIME_FAILURE;
    if (!world.attached) return XR_ERROR_ACTIONSET_NOT_ATTACHED;
    const Action* action = ActionOf(info->action);
    if (action == nullptr || action->type != XR_ACTION_TYPE_POSE_INPUT) return XR_ERROR_ACTION_TYPE_MISMATCH;
    if (info->poseInActionSpace.orientation.w != 1.0f) return XR_ERROR_POSE_INVALID;
    world.spaces.emplace_back(action->name, PathText(info->subactionPath));
    *space = HandleFrom<XrSpace>(world.spaces.size());
    return XR_SUCCESS;
}

inline XrResult XRAPI_PTR DestroySpace(XrSpace space) {
    world.calls.push_back("destroy_space:" + std::to_string(ValueOf(space)));
    return XR_SUCCESS;
}

inline XrResult XRAPI_PTR Locate(XrSpace space, XrSpace base, XrTime time, XrSpaceLocation* location) {
    world.calls.push_back("locate");
    if (XR_FAILED(world.locate_result)) return world.locate_result;
    const std::uintptr_t index = ValueOf(space);
    if (index < 1 || index > world.spaces.size() || base == XR_NULL_HANDLE || time <= 0) {
        return XR_ERROR_VALIDATION_FAILURE;
    }
    const auto found = world.locations.find(world.spaces[index - 1]);
    *location = found == world.locations.end() ? Valid(0, 0, 0) : found->second;
    return XR_SUCCESS;
}

inline XrResult XRAPI_PTR Apply(XrSession, const XrHapticActionInfo* info, const XrHapticBaseHeader* header) {
    world.calls.push_back("apply_haptic");
    if (header->type != XR_TYPE_HAPTIC_VIBRATION) return XR_ERROR_VALIDATION_FAILURE;
    world.last_vibration = *reinterpret_cast<const XrHapticVibration*>(header);
    world.last_haptic_hand = PathText(info->subactionPath);
    const Action* action = ActionOf(info->action);
    if (action == nullptr || action->type != XR_ACTION_TYPE_VIBRATION_OUTPUT) return XR_ERROR_ACTION_TYPE_MISMATCH;
    return world.haptic_result;
}

inline XrResult XRAPI_PTR Stop(XrSession, const XrHapticActionInfo* info) {
    world.calls.push_back("stop_haptic");
    world.last_haptic_hand = PathText(info->subactionPath);
    return world.haptic_result;
}

inline xr::InputApi Api() {
    return {
        .create_action_set = CreateSet,
        .destroy_action_set = DestroySet,
        .create_action = CreateAction,
        .string_to_path = StringToPath,
        .suggest_bindings = Suggest,
        .attach_action_sets = Attach,
        .sync_actions = Sync,
        .get_boolean = GetBoolean,
        .get_float = GetFloat,
        .get_vector2 = GetVector2,
        .create_action_space = CreateSpace,
        .destroy_space = DestroySpace,
        .locate_space = Locate,
        .apply_haptic = Apply,
        .stop_haptic = Stop,
    };
}

}  // namespace fake
