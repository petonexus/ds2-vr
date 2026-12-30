// What the mod asks of the controllers, and where each request is bound on each kind of controller.
// The tables are plain data: another controller is one more row group in touch_profile.cpp.
#pragma once

#include <openxr/openxr.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace xr {

enum class Hand : std::uint8_t { Left, Right };

inline constexpr std::array<Hand, 2> kHands = {Hand::Left, Hand::Right};

// A value for each hand.
template <typename T>
struct PerHand {
    T left{}, right{};
    T& operator[](Hand hand) { return hand == Hand::Left ? left : right; }
    const T& operator[](Hand hand) const { return hand == Hand::Left ? left : right; }
};

// One OpenXR action for each, shared by both hands and read per hand.
enum class Input : std::uint8_t {
    GripPose,         // where the controller is held
    AimPose,          // where it points
    Trigger,          // 0 to 1
    Squeeze,          // 0 to 1, the grip button
    Thumbstick,       // x and y, -1 to 1
    ThumbstickClick,
    PrimaryButton,    // A on the right controller, X on the left
    SecondaryButton,  // B on the right controller, Y on the left
    MenuButton,
    ThumbTouch,       // the thumb is on the controller: the thumbrest, the stick or a face button is touched
    Haptic,           // output
    TrackpadForce,    // optional Index pressure strip, 0 to 1
};

inline constexpr std::size_t kStandardInputCount = static_cast<std::size_t>(Input::TrackpadForce);
inline constexpr std::size_t kInputCount = kStandardInputCount + 1;

struct InputInfo {
    const char* name;   // the action's name, unique in the set
    const char* label;  // what the headset software shows when the player rebinds
    XrActionType type;
};

const InputInfo& InfoOf(Input input);

struct Binding {
    Input input;
    Hand hand;
    const char* path;  // the full path of the physical input, under /user/hand/left or /user/hand/right
};

struct ControllerProfile {
    const char* path;  // the interaction profile
    std::span<const Binding> bindings;
};

// The first profile is the one the mod is built for (the Touch controllers). The others have rows only for the inputs
// that kind of controller has.
std::span<const ControllerProfile> ControllerProfiles(bool index = false);

// "/user/hand/left" or "/user/hand/right", the subaction path of every action.
const char* HandPath(Hand hand);

}  // namespace xr
