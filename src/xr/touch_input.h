// The controllers as the game sees them: set up once the session exists, read once per frame.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "core/made_frame.h"
#include "xr/action_sync.h"
#include "xr/hand_spaces.h"
#include "xr/haptics.h"

namespace xr {

struct ControllerFrame {
    bool focused = false;  // the runtime gives this program input now; false while another program has the focus
    PerHand<HandInput> input;
    PerHand<ControllerPoses> pose;
    bool sticks_swapped = false;

    Hand StickHand(Hand hand) const {
        if (!sticks_swapped) return hand;
        return hand == Hand::Left ? Hand::Right : Hand::Left;
    }
};

// The headset says nothing of the menu button now, which it gives as one that is up: without its controller, or while another program has the focus.
inline bool MenuLost(const ControllerFrame& frame) { return frame.input.left.menu_inactive || !frame.focused; }

// Where both hands are, as far as the headset sees them.
inline core::Grips GripsOf(const ControllerFrame& frame) {
    const auto at = [](const HandPose& grip) { return grip.valid && grip.tracked ? std::optional(grip.pose) : std::nullopt; };
    return {at(frame.pose.left.grip), at(frame.pose.right.grip)};
}

class TouchInput {
public:
    // Creates the actions, attaches them to the session and creates the hand spaces. Null, with the reason in `error`,
    // when any step fails. Call it after Session::Open and before the first Session::Poll; the runtime accepts only one
    // attachment per session. `instance`, `session` and `base_space` must outlive it, and it must be destroyed before the
    // session, because the session owns the spaces.
    static std::unique_ptr<TouchInput> Open(const InputApi& api, XrInstance instance, XrSession session,
                                            XrSpace base_space, std::string& error, bool index = false);
    ~TouchInput();
    TouchInput(const TouchInput&) = delete;
    TouchInput& operator=(const TouchInput&) = delete;

    // How many controller profiles the runtime took the bindings of.
    std::uint32_t profiles_suggested() const { return profile_.profiles_suggested; }

    // Call once per frame, between xrWaitFrame and xrEndFrame, with that frame's display time. Fills `frame` with the
    // inputs and with both controllers located in the base space at that time. False, with the reason in `error` and an
    // empty frame, when this frame has no controllers; the session goes on, and Session says when it ends.
    bool Update(XrTime display_time, ControllerFrame& frame, std::string& error);

    // True when the runtime vibrated the controller. Never a reason to end the session.
    bool Pulse(Hand hand, float amplitude, XrDuration duration, float frequency_hz = 0.0f);
    bool StopPulse(Hand hand);

private:
    explicit TouchInput(const InputApi& api) : api_(api) {}

    HapticRequest Request(Hand hand) const;

    InputApi api_;
    XrSession session_ = XR_NULL_HANDLE;
    XrSpace base_space_ = XR_NULL_HANDLE;
    ActionProfile profile_;
    ActionSession actions_;
    HandSpaces spaces_;
};

}  // namespace xr
