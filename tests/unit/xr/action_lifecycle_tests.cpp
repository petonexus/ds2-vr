#include "xr/action_lifecycle.h"

#include "fake_input.h"

namespace {

using fake::Require;
using fake::world;

const XrInstance kInstance = fake::HandleFrom<XrInstance>(0x1000);

bool AllEmpty(const xr::ActionProfile& profile) {
    for (const XrAction action : profile.actions) {
        if (action != XR_NULL_HANDLE) return false;
    }
    return profile.action_set == XR_NULL_HANDLE;
}

void TestCreate() {
    fake::Reset();
    xr::ActionProfile profile;
    Require(xr::CreateActionProfile(fake::Api(), kInstance, &profile) == xr::ActionStatus::Ready &&
                profile.status == xr::ActionStatus::Ready,
            "the actions are created");
    Require(world.Count("create_set") == 1 && world.actions.size() == xr::kStandardInputCount,
            "one set, one action for each standard input and no extra actions on Touch");
    for (std::size_t index = 0; index < xr::kStandardInputCount; ++index) {
        const xr::InputInfo& info = xr::InfoOf(static_cast<xr::Input>(index));
        const fake::Action& action = world.actions[index];
        Require(action.name == info.name && action.type == info.type &&
                    action.subactions == std::vector<std::string>{"/user/hand/left", "/user/hand/right"},
                "each action has its name and kind, and is read per hand");
        Require(profile.actions[index] == fake::HandleFrom<XrAction>(index + 1),
            "the profile keeps the handles in order");
    }
    Require(fake::PathText(profile.hand_paths.left) == "/user/hand/left" &&
                fake::PathText(profile.hand_paths.right) == "/user/hand/right",
            "the hand paths are kept for reading and for vibrating");

    // Each profile is suggested whole, with the table's paths on the table's actions.
    const auto profiles = xr::ControllerProfiles();
    Require(profile.profiles_suggested == profiles.size() && world.suggestions.size() == profiles.size(),
            "every controller profile is suggested");
    for (std::size_t p = 0; p < profiles.size(); ++p) {
        const fake::Suggestion& suggestion = world.suggestions[p];
        Require(suggestion.profile == profiles[p].path && suggestion.bindings.size() == profiles[p].bindings.size(),
                "the suggestion is the table, in order");
        for (std::size_t b = 0; b < profiles[p].bindings.size(); ++b) {
            Require(suggestion.bindings[b].first == xr::InfoOf(profiles[p].bindings[b].input).name &&
                        suggestion.bindings[b].second == profiles[p].bindings[b].path,
                    "each path is bound to the action of its input");
        }
    }
    Require(world.Count("destroy_set") == 0, "nothing is destroyed on success");

    xr::DestroyActionProfile(fake::Api(), &profile);
    Require(world.Count("destroy_set") == 1 && AllEmpty(profile) && profile.status == xr::ActionStatus::Inactive,
            "destroying the profile destroys the set, and the actions with it");
    xr::DestroyActionProfile(fake::Api(), &profile);
    Require(world.Count("destroy_set") == 1, "a profile is destroyed once");
}

void TestRefusedProfiles() {
    fake::Reset();
    world.refused_profiles.insert(xr::ControllerProfiles()[1].path);
    xr::ActionProfile profile;
    Require(xr::CreateActionProfile(fake::Api(), kInstance, &profile) == xr::ActionStatus::Ready &&
                profile.profiles_suggested == 1 && world.suggestions.size() == 1 &&
                world.suggestions[0].profile == xr::ControllerProfiles()[0].path,
            "a profile the runtime refuses is skipped and the others stand");

    fake::Reset();
    for (const xr::ControllerProfile& controller : xr::ControllerProfiles()) {
        world.refused_profiles.insert(controller.path);
    }
    Require(xr::CreateActionProfile(fake::Api(), kInstance, &profile) == xr::ActionStatus::SuggestBindingsFailed &&
                profile.xr_result == XR_ERROR_PATH_UNSUPPORTED && AllEmpty(profile) && world.Count("destroy_set") == 1,
            "no profile taken: the creation fails and leaves nothing behind");
}

void TestFailuresRollBack() {
    fake::Reset();
    world.fail_create_action = 5;
    xr::ActionProfile profile;
    Require(xr::CreateActionProfile(fake::Api(), kInstance, &profile) == xr::ActionStatus::CreateActionFailed &&
                profile.xr_result == XR_ERROR_RUNTIME_FAILURE && AllEmpty(profile) && world.Count("destroy_set") == 1 &&
                world.suggestions.empty(),
            "a failed action rolls back the set, before any binding is suggested");

    fake::Reset();
    world.fail_path = "/user/hand/right";
    Require(xr::CreateActionProfile(fake::Api(), kInstance, &profile) == xr::ActionStatus::StringToPathFailed &&
                AllEmpty(profile) && world.Count("destroy_set") == 1 && world.actions.empty(),
            "a hand path the runtime cannot make rolls back the set");

    fake::Reset();
    // One binding path the runtime cannot make: that profile is skipped, not the creation.
    world.fail_path = "/user/hand/left/input/trigger/value";
    Require(xr::CreateActionProfile(fake::Api(), kInstance, &profile) == xr::ActionStatus::Ready &&
                profile.profiles_suggested == 1 && world.suggestions[0].profile == xr::ControllerProfiles()[1].path,
            "a binding path the runtime cannot make costs only its profile");
}

void TestInvalidInput() {
    fake::Reset();
    xr::ActionProfile profile;
    Require(xr::CreateActionProfile(fake::Api(), XR_NULL_HANDLE, &profile) == xr::ActionStatus::InvalidInput &&
                world.calls.empty(),
            "no instance: nothing is called");
    Require(xr::CreateActionProfile(fake::Api(), kInstance, nullptr) == xr::ActionStatus::InvalidInput,
            "no profile to fill");
    xr::DestroyActionProfile(fake::Api(), nullptr);
    Require(std::string(xr::ActionStatusName(xr::ActionStatus::Ready)) == "ready", "the status has a name");
}

}  // namespace

int main() {
    TestCreate();
    TestRefusedProfiles();
    TestFailuresRollBack();
    TestInvalidInput();
    std::cout << "[PASS] The action set is created whole, suggested for every profile and rolled back on failure.\n";
}
