#include "xr/touch_profile.h"

namespace xr {
namespace {

constexpr Hand L = Hand::Left;
constexpr Hand R = Hand::Right;

constexpr InputInfo kInputs[kInputCount] = {
    {"grip_pose", "Grip pose", XR_ACTION_TYPE_POSE_INPUT},
    {"aim_pose", "Aim pose", XR_ACTION_TYPE_POSE_INPUT},
    {"trigger", "Trigger", XR_ACTION_TYPE_FLOAT_INPUT},
    {"squeeze", "Grip button", XR_ACTION_TYPE_FLOAT_INPUT},
    {"thumbstick", "Thumbstick", XR_ACTION_TYPE_VECTOR2F_INPUT},
    {"thumbstick_click", "Thumbstick click", XR_ACTION_TYPE_BOOLEAN_INPUT},
    {"primary_button", "A or X button", XR_ACTION_TYPE_BOOLEAN_INPUT},
    {"secondary_button", "B or Y button", XR_ACTION_TYPE_BOOLEAN_INPUT},
    {"menu_button", "Menu button", XR_ACTION_TYPE_BOOLEAN_INPUT},
    {"thumb_touch", "Thumb on the controller", XR_ACTION_TYPE_BOOLEAN_INPUT},
    {"haptic", "Vibration", XR_ACTION_TYPE_VIBRATION_OUTPUT},
    {"trackpad_force", "Trackpad pressure", XR_ACTION_TYPE_FLOAT_INPUT},
};

constexpr Binding kTouch[] = {
    {Input::GripPose, L, "/user/hand/left/input/grip/pose"},
    {Input::GripPose, R, "/user/hand/right/input/grip/pose"},
    {Input::AimPose, L, "/user/hand/left/input/aim/pose"},
    {Input::AimPose, R, "/user/hand/right/input/aim/pose"},
    {Input::Trigger, L, "/user/hand/left/input/trigger/value"},
    {Input::Trigger, R, "/user/hand/right/input/trigger/value"},
    {Input::Squeeze, L, "/user/hand/left/input/squeeze/value"},
    {Input::Squeeze, R, "/user/hand/right/input/squeeze/value"},
    {Input::Thumbstick, L, "/user/hand/left/input/thumbstick"},
    {Input::Thumbstick, R, "/user/hand/right/input/thumbstick"},
    {Input::ThumbstickClick, L, "/user/hand/left/input/thumbstick/click"},
    {Input::ThumbstickClick, R, "/user/hand/right/input/thumbstick/click"},
    {Input::PrimaryButton, L, "/user/hand/left/input/x/click"},
    {Input::PrimaryButton, R, "/user/hand/right/input/a/click"},
    {Input::SecondaryButton, L, "/user/hand/left/input/y/click"},
    {Input::SecondaryButton, R, "/user/hand/right/input/b/click"},
    {Input::MenuButton, L, "/user/hand/left/input/menu/click"},  // the right one belongs to the system
    {Input::ThumbTouch, L, "/user/hand/left/input/thumbrest/touch"},
    {Input::ThumbTouch, L, "/user/hand/left/input/thumbstick/touch"},
    {Input::ThumbTouch, L, "/user/hand/left/input/x/touch"},
    {Input::ThumbTouch, L, "/user/hand/left/input/y/touch"},
    {Input::ThumbTouch, R, "/user/hand/right/input/thumbrest/touch"},
    {Input::ThumbTouch, R, "/user/hand/right/input/thumbstick/touch"},
    {Input::ThumbTouch, R, "/user/hand/right/input/a/touch"},
    {Input::ThumbTouch, R, "/user/hand/right/input/b/touch"},
    {Input::Haptic, L, "/user/hand/left/output/haptic"},
    {Input::Haptic, R, "/user/hand/right/output/haptic"},
};

// A controller with one button: the select click stands in for the trigger (a boolean input bound to a float action
// reads 0 or 1).
constexpr Binding kSimple[] = {
    {Input::GripPose, L, "/user/hand/left/input/grip/pose"},
    {Input::GripPose, R, "/user/hand/right/input/grip/pose"},
    {Input::AimPose, L, "/user/hand/left/input/aim/pose"},
    {Input::AimPose, R, "/user/hand/right/input/aim/pose"},
    {Input::Trigger, L, "/user/hand/left/input/select/click"},
    {Input::Trigger, R, "/user/hand/right/input/select/click"},
    {Input::MenuButton, L, "/user/hand/left/input/menu/click"},
    {Input::MenuButton, R, "/user/hand/right/input/menu/click"},
    {Input::Haptic, L, "/user/hand/left/output/haptic"},
    {Input::Haptic, R, "/user/hand/right/output/haptic"},
};

// On Index both hands have A/B. System may be reserved by SteamVR. Read the pad pressure separately
// from thumb contact so resting a thumb on it cannot open the panel.
constexpr Binding kIndex[] = {
    {Input::GripPose, L, "/user/hand/left/input/grip/pose"},
    {Input::GripPose, R, "/user/hand/right/input/grip/pose"},
    {Input::AimPose, L, "/user/hand/left/input/aim/pose"},
    {Input::AimPose, R, "/user/hand/right/input/aim/pose"},
    {Input::Trigger, L, "/user/hand/left/input/trigger/value"},
    {Input::Trigger, R, "/user/hand/right/input/trigger/value"},
    {Input::Squeeze, L, "/user/hand/left/input/squeeze/value"},
    {Input::Squeeze, R, "/user/hand/right/input/squeeze/value"},
    {Input::Thumbstick, L, "/user/hand/left/input/thumbstick"},
    {Input::Thumbstick, R, "/user/hand/right/input/thumbstick"},
    {Input::ThumbstickClick, L, "/user/hand/left/input/thumbstick/click"},
    {Input::ThumbstickClick, R, "/user/hand/right/input/thumbstick/click"},
    {Input::PrimaryButton, L, "/user/hand/left/input/a/click"},
    {Input::PrimaryButton, R, "/user/hand/right/input/a/click"},
    {Input::SecondaryButton, L, "/user/hand/left/input/b/click"},
    {Input::SecondaryButton, R, "/user/hand/right/input/b/click"},
    {Input::TrackpadForce, L, "/user/hand/left/input/trackpad/force"},
    {Input::TrackpadForce, R, "/user/hand/right/input/trackpad/force"},
    {Input::ThumbTouch, L, "/user/hand/left/input/trackpad/touch"},
    {Input::ThumbTouch, L, "/user/hand/left/input/thumbstick/touch"},
    {Input::ThumbTouch, L, "/user/hand/left/input/a/touch"},
    {Input::ThumbTouch, L, "/user/hand/left/input/b/touch"},
    {Input::ThumbTouch, R, "/user/hand/right/input/trackpad/touch"},
    {Input::ThumbTouch, R, "/user/hand/right/input/thumbstick/touch"},
    {Input::ThumbTouch, R, "/user/hand/right/input/a/touch"},
    {Input::ThumbTouch, R, "/user/hand/right/input/b/touch"},
    {Input::Haptic, L, "/user/hand/left/output/haptic"},
    {Input::Haptic, R, "/user/hand/right/output/haptic"},
};

constexpr ControllerProfile kProfiles[] = {
    {"/interaction_profiles/oculus/touch_controller", kTouch},
    {"/interaction_profiles/khr/simple_controller", kSimple},
    {"/interaction_profiles/valve/index_controller", kIndex},
};

}  // namespace

const InputInfo& InfoOf(Input input) { return kInputs[static_cast<std::size_t>(input)]; }

std::span<const ControllerProfile> ControllerProfiles(bool index) {
    return std::span<const ControllerProfile>(kProfiles).first(index ? 3 : 2);
}

const char* HandPath(Hand hand) { return hand == Hand::Left ? "/user/hand/left" : "/user/hand/right"; }

}  // namespace xr
