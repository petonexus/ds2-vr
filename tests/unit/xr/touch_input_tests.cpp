#include "xr/touch_input.h"

#include "fake_input.h"

namespace {

using fake::Require;
using fake::world;

const XrInstance kInstance = fake::HandleFrom<XrInstance>(0x1000);
const XrSession kSession = fake::HandleFrom<XrSession>(0x2000);
const XrSpace kBase = fake::HandleFrom<XrSpace>(0x3000);
const std::string kLeft = "/user/hand/left";
const std::string kRight = "/user/hand/right";

std::size_t IndexOf(const std::string& call) {
    for (std::size_t i = 0; i < world.calls.size(); ++i) {
        if (world.calls[i] == call) return i;
    }
    return world.calls.size();
}

std::unique_ptr<xr::TouchInput> Open(std::string& error) {
    return xr::TouchInput::Open(fake::Api(), kInstance, kSession, kBase, error);
}

void TestOpenOrder() {
    fake::Reset();
    std::string error;
    {
        const auto input = Open(error);
        Require(input != nullptr && error.empty() && input->profiles_suggested() == xr::ControllerProfiles().size(),
                "the controllers open and the profiles are suggested");
        // The runtime takes bindings only before the attach, and spaces only after it.
        Require(IndexOf("create_set") < IndexOf("suggest:/interaction_profiles/oculus/touch_controller") &&
                    IndexOf("suggest:/interaction_profiles/khr/simple_controller") < IndexOf("attach") &&
                    IndexOf("attach") < IndexOf("create_space") && world.Count("create_space") == 4,
                "the set is made and bound first, then attached, then the spaces are made");
        Require(world.Count("destroy_set") == 0 && world.CountPrefix("destroy_space") == 0,
            "nothing is destroyed while it lives");
    }
    Require(world.CountPrefix("destroy_space") == 4 && world.Count("destroy_set") == 1,
        "everything is destroyed with it");
    Require(world.calls.back() == "destroy_set", "the spaces go first, then the set");
}

void TestOpenFailures() {
    std::string error;
    fake::Reset();
    world.fail_create_action = 2;
    Require(Open(error) == nullptr && error.find("created") != std::string::npos && world.Count("destroy_set") == 1,
            "an action that cannot be made: no controllers, no leftover set");

    fake::Reset();
    world.attach_result = XR_ERROR_RUNTIME_FAILURE;
    Require(Open(error) == nullptr && error.find("attached") != std::string::npos && world.Count("destroy_set") == 1 &&
                world.Count("create_space") == 0,
            "an attach the runtime refuses: no controllers, no leftover set, no spaces");

    fake::Reset();
    world.fail_create_space = 4;
    Require(Open(error) == nullptr && error.find("poses") != std::string::npos &&
        world.CountPrefix("destroy_space") == 3 &&
                world.Count("destroy_set") == 1,
            "a hand space that cannot be made: the ones made and the set are destroyed");
}

void TestUpdate() {
    fake::Reset();
    std::string error;
    const auto input = Open(error);
    world.floats[{"trigger", kLeft}] = 1.0f;
    world.vectors[{"thumbstick", kRight}] = {0.0f, 1.0f};
    world.locations[{"grip_pose", kLeft}] = fake::Valid(-0.3f, 1.1f, -0.4f);
    world.locations[{"grip_pose", kRight}] = fake::Valid(0.3f, 1.2f, -0.5f);
    xr::ControllerFrame frame;
    Require(input->Update(123, frame, error) && error.empty() && frame.focused, "a frame is read");
    Require(frame.input.left.active && frame.input.left.trigger == 1.0f && frame.input.right.trigger == 0.0f &&
                frame.input.right.stick_y == 1.0f && frame.input.left.stick_y == 0.0f,
            "the inputs are those of their hands");
    Require(frame.pose.left.grip.pose.position.x == -0.3f && frame.pose.right.grip.pose.position.x == 0.3f &&
                frame.pose.right.grip.tracked && frame.pose.left.aim.valid,
            "and so are the poses");

    // Another program has the focus: no inputs, and no poses to look for.
    const std::size_t located = world.Count("locate");
    world.sync_result = XR_SESSION_NOT_FOCUSED;
    Require(input->Update(124, frame, error) && !frame.focused && !frame.input.left.active &&
        frame.input.left.trigger == 0.0f &&
                !frame.pose.left.grip.valid && world.Count("locate") == located,
            "without the focus the frame is empty and nothing is located");
    world.sync_result = XR_SESSION_LOSS_PENDING;
    Require(input->Update(125, frame, error) && !frame.focused && world.Count("locate") == located,
            "a pending loss does not vouch for a fresh sample");
    world.sync_result = XR_SUCCESS;
    Require(input->Update(126, frame, error) && frame.focused && frame.input.left.trigger == 1.0f,
            "the focus comes back");
}

void TestUpdateFailures() {
    fake::Reset();
    std::string error;
    const auto input = Open(error);
    world.floats[{"trigger", kLeft}] = 1.0f;
    xr::ControllerFrame frame;
    Require(input->Update(123, frame, error) && frame.input.left.trigger == 1.0f, "a first frame");

    world.sync_result = XR_ERROR_RUNTIME_FAILURE;
    Require(!input->Update(124, frame, error) && !error.empty() && !frame.focused && frame.input.left.trigger == 0.0f,
            "a failed sync: false, the reason, and an empty frame");
    world.sync_result = XR_SUCCESS;
    world.locate_result = XR_ERROR_RUNTIME_FAILURE;
    Require(!input->Update(125, frame, error) && error.find("located") != std::string::npos && !frame.focused &&
                frame.input.left.trigger == 0.0f,
            "a failed locate: false, the reason, and an empty frame, with no inputs from half a sample");
    world.locate_result = XR_SUCCESS;
    Require(input->Update(126, frame, error) && error.empty() && frame.input.left.trigger == 1.0f,
            "the next frame is fine, and the error is cleared");
    Require(!input->Update(0, frame, error), "a frame without a display time has no controllers");
}

void TestPulse() {
    fake::Reset();
    std::string error;
    const auto input = Open(error);
    Require(input->Pulse(xr::Hand::Right, 0.6f, 120'000'000, 90.0f) && world.last_haptic_hand == kRight &&
                world.last_vibration.amplitude == 0.6f && world.last_vibration.duration == 120'000'000 &&
                world.last_vibration.frequency == 90.0f,
            "a pulse reaches the right hand with what was asked");
    Require(input->Pulse(xr::Hand::Left, 0.2f, 50'000'000) && world.last_haptic_hand == kLeft &&
                world.last_vibration.frequency == 0.0f,
            "the left hand has its own, and the frequency is the runtime's by default");
    const std::size_t pulses = world.Count("apply_haptic");
    Require(!input->Pulse(xr::Hand::Left, 0.0f, 50'000'000) && world.Count("apply_haptic") == pulses,
            "a pulse with no strength is refused before the call");
    world.haptic_result = XR_SESSION_NOT_FOCUSED;
    Require(!input->Pulse(xr::Hand::Left, 0.5f, 50'000'000), "a pulse that makes no vibration is not reported as one");
    world.haptic_result = XR_SUCCESS;
    Require(input->StopPulse(xr::Hand::Right) && world.last_haptic_hand == kRight, "a pulse is stopped on its hand");
}

}  // namespace

int main() {
    TestOpenOrder();
    TestOpenFailures();
    TestUpdate();
    TestUpdateFailures();
    TestPulse();
    std::cout << "[PASS] The controllers open in the order OpenXR allows, read once per frame and clean up.\n";
}
