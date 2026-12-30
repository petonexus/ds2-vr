#include "xr/touch_profile.h"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <set>
#include <string>
#include <utility>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        std::exit(1);
    }
}

bool EndsWith(const std::string& text, const char* suffix) {
    const std::size_t length = std::strlen(suffix);
    return text.size() >= length && text.compare(text.size() - length, length, suffix) == 0;
}

bool StartsWith(const std::string& text, const std::string& prefix) { return text.rfind(prefix, 0) == 0; }

// What a path ends in must suit the kind of action, whatever the controller.
bool PathSuits(xr::Input input, const std::string& path) {
    switch (xr::InfoOf(input).type) {
    case XR_ACTION_TYPE_POSE_INPUT: return EndsWith(path, "/pose");
    case XR_ACTION_TYPE_FLOAT_INPUT: return EndsWith(path, "/value") || EndsWith(path, "/click") || EndsWith(path, "/force");
    case XR_ACTION_TYPE_VECTOR2F_INPUT: return EndsWith(path, "/thumbstick");
    case XR_ACTION_TYPE_BOOLEAN_INPUT: return EndsWith(path, "/click") || EndsWith(path, "/touch");
    case XR_ACTION_TYPE_VIBRATION_OUTPUT: return EndsWith(path, "/output/haptic");
    default: return false;
    }
}

const xr::Binding* Find(const xr::ControllerProfile& profile, xr::Input input, xr::Hand hand) {
    for (const xr::Binding& binding : profile.bindings) {
        if (binding.input == input && binding.hand == hand) return &binding;
    }
    return nullptr;
}

void TestInputs() {
    std::set<std::string> names, labels;
    for (std::size_t index = 0; index < xr::kInputCount; ++index) {
        const xr::InputInfo& info = xr::InfoOf(static_cast<xr::Input>(index));
        Require(info.name[0] != '\0' && info.label[0] != '\0', "every input has a name and a label");
        for (const char* c = info.name; *c != '\0'; ++c) {
            Require((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '-' || *c == '.',
                    "an action name uses only the characters OpenXR allows");
        }
        names.insert(info.name);
        labels.insert(info.label);
    }
    Require(names.size() == xr::kInputCount && labels.size() == xr::kInputCount, "names and labels are unique");
    Require(xr::InfoOf(xr::Input::Trigger).type == XR_ACTION_TYPE_FLOAT_INPUT &&
                xr::InfoOf(xr::Input::Thumbstick).type == XR_ACTION_TYPE_VECTOR2F_INPUT &&
                xr::InfoOf(xr::Input::GripPose).type == XR_ACTION_TYPE_POSE_INPUT &&
                xr::InfoOf(xr::Input::Haptic).type == XR_ACTION_TYPE_VIBRATION_OUTPUT,
            "the kinds of the main actions");
}

void TestEveryBinding() {
    const auto profiles = xr::ControllerProfiles(true);
    Require(xr::ControllerProfiles().size() == 2 && profiles.size() == 3, "Index bindings require explicit opt-in");
    Require(std::strcmp(profiles[0].path, "/interaction_profiles/oculus/touch_controller") == 0,
            "the first profile is the Touch controllers");
    Require(std::strcmp(profiles[1].path, "/interaction_profiles/khr/simple_controller") == 0,
            "the simple controller follows");
    std::set<std::string> profile_paths;
    for (const xr::ControllerProfile& profile : profiles) {
        Require(profile_paths.insert(profile.path).second, "a profile is listed once");
        Require(StartsWith(profile.path, "/interaction_profiles/"), "a profile path starts where OpenXR says");
        std::set<std::string> seen;
        for (const xr::Binding& binding : profile.bindings) {
            const std::string path = binding.path;
            Require(StartsWith(path, std::string(xr::HandPath(binding.hand)) + "/"),
                    "a binding is under the hand it is listed for");
            Require(PathSuits(binding.input, path), "the path suits the kind of the action");
            Require(seen.insert(std::to_string(static_cast<int>(binding.input)) + path).second,
                    "an input is bound to a path once");
            Require(binding.input == xr::Input::ThumbTouch ||
                        Find(profile, binding.input, binding.hand) == &binding,
                    "only the thumb touch is bound to several paths of a hand");
        }
    }
}

void TestTouchControllers() {
    const xr::ControllerProfile& touch = xr::ControllerProfiles()[0];
    for (std::size_t index = 0; index < xr::kInputCount; ++index) {
        const xr::Input input = static_cast<xr::Input>(index);
        for (const xr::Hand hand : xr::kHands) {
            const bool right_menu = input == xr::Input::MenuButton && hand == xr::Hand::Right;
            Require((Find(touch, input, hand) != nullptr) == (!right_menu && input != xr::Input::TrackpadForce),
                    "Touch has no trackpad and the right Menu belongs to the system");
        }
    }
    // The path of each input on each hand, written out once more as the oracle for the table.
    const std::pair<xr::Input, const char*> same_on_both_hands[] = {
        {xr::Input::GripPose, "/input/grip/pose"},         {xr::Input::AimPose, "/input/aim/pose"},
        {xr::Input::Trigger, "/input/trigger/value"},      {xr::Input::Squeeze, "/input/squeeze/value"},
        {xr::Input::Thumbstick, "/input/thumbstick"},      {xr::Input::ThumbstickClick, "/input/thumbstick/click"},
        {xr::Input::Haptic, "/output/haptic"},
    };
    for (const auto& [input, suffix] : same_on_both_hands) {
        for (const xr::Hand hand : xr::kHands) {
            Require(std::string(Find(touch, input, hand)->path) == std::string(xr::HandPath(hand)) + suffix,
                    "each input is on its own path of its own hand");
        }
    }
    const auto path = [&](xr::Input input, xr::Hand hand) { return std::string(Find(touch, input, hand)->path); };
    Require(path(xr::Input::PrimaryButton, xr::Hand::Right) == "/user/hand/right/input/a/click" &&
                path(xr::Input::PrimaryButton, xr::Hand::Left) == "/user/hand/left/input/x/click" &&
                path(xr::Input::SecondaryButton, xr::Hand::Right) == "/user/hand/right/input/b/click" &&
                path(xr::Input::SecondaryButton, xr::Hand::Left) == "/user/hand/left/input/y/click",
            "A and X are the primary buttons, B and Y the secondary ones");
    Require(path(xr::Input::MenuButton, xr::Hand::Left) == "/user/hand/left/input/menu/click",
            "the menu button is the left controller's");
    std::set<std::string> thumb;
    for (const xr::Binding& binding : touch.bindings) {
        if (binding.input == xr::Input::ThumbTouch && binding.hand == xr::Hand::Right) thumb.insert(binding.path);
    }
    Require(thumb == std::set<std::string>{"/user/hand/right/input/thumbrest/touch",
                                           "/user/hand/right/input/thumbstick/touch",
                                           "/user/hand/right/input/a/touch", "/user/hand/right/input/b/touch"},
            "a thumb on the rest, the stick or a face button counts as a thumb touch");
}

void TestIndexControllers() {
    const auto& profile = xr::ControllerProfiles(true)[2];
    Require(std::string(profile.path) == "/interaction_profiles/valve/index_controller", "the native Index profile");
    for (const xr::Hand hand : xr::kHands) {
        for (std::size_t index = 0; index < xr::kInputCount; ++index) {
            const auto input = static_cast<xr::Input>(index);
            Require((Find(profile, input, hand) != nullptr) == (input != xr::Input::MenuButton),
                    "Index binds each control except Menu, reserving the system button");
        }
        const auto path = [&](xr::Input input, const char* suffix) {
            return Find(profile, input, hand)->path == std::string(xr::HandPath(hand)) + suffix;
        };
        Require(path(xr::Input::PrimaryButton, "/input/a/click") && path(xr::Input::SecondaryButton, "/input/b/click") &&
                    path(xr::Input::TrackpadForce, "/input/trackpad/force") && path(xr::Input::Squeeze, "/input/squeeze/value"),
                "Index has A/B and an independent pressure strip on both hands");
    }
    for (const auto& binding : profile.bindings)
        Require(std::string(binding.path).find("/system/") == std::string::npos, "the system button stays free");
}

void TestSimpleController() {
    const xr::ControllerProfile& simple = xr::ControllerProfiles()[1];
    for (const xr::Hand hand : xr::kHands) {
        Require(Find(simple, xr::Input::GripPose, hand) && Find(simple, xr::Input::AimPose, hand) &&
                    Find(simple, xr::Input::Haptic, hand) && Find(simple, xr::Input::Trigger, hand) &&
                    Find(simple, xr::Input::MenuButton, hand),
                "the simple controller gives the poses, a pull, the menu and vibration on both hands");
        Require(Find(simple, xr::Input::Squeeze, hand) == nullptr && Find(simple, xr::Input::Thumbstick,
            hand) == nullptr,
                "and nothing it does not have");
    }
}

}  // namespace

int main() {
    TestInputs();
    TestEveryBinding();
    TestTouchControllers();
    TestIndexControllers();
    TestSimpleController();
    xr::PerHand<int> hands;
    hands[xr::Hand::Right] = 2;
    Require(hands.right == 2 && hands.left == 0 && hands[xr::Hand::Left] == 0, "PerHand picks the hand");
    Require(std::strcmp(xr::HandPath(xr::Hand::Left), "/user/hand/left") == 0 &&
                std::strcmp(xr::HandPath(xr::Hand::Right), "/user/hand/right") == 0,
            "the subaction paths");
    std::cout << "[PASS] The controller tables hold valid, complete bindings.\n";
}
