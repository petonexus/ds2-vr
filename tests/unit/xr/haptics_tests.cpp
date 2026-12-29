#include "xr/haptics.h"

#include <limits>

#include "fake_input.h"
#include "xr/action_lifecycle.h"

namespace {

using fake::Require;
using fake::world;

xr::HapticRequest Request() {
    xr::ActionProfile profile;
    Require(xr::CreateActionProfile(fake::Api(), fake::HandleFrom<XrInstance>(0x1000),
        &profile) == xr::ActionStatus::Ready,
            "the profile is created");
    xr::HapticRequest request;
    request.session = fake::HandleFrom<XrSession>(0x2000);
    request.action = profile.actions[static_cast<std::size_t>(xr::Input::Haptic)];
    request.hand_path = profile.hand_paths.right;
    request.duration = 250'000'000;
    request.frequency_hz = 160.0f;
    request.amplitude = 0.8f;
    return request;
}

void TestApply() {
    fake::Reset();
    const xr::HapticRequest request = Request();
    XrResult result = XR_ERROR_RUNTIME_FAILURE;
    Require(xr::ApplyHaptic(fake::Api(), request, &result) == xr::HapticStatus::Applied && result == XR_SUCCESS &&
                world.Count("apply_haptic") == 1,
            "a pulse is applied");
    Require(world.last_vibration.duration == 250'000'000 && world.last_vibration.frequency == 160.0f &&
                world.last_vibration.amplitude == 0.8f && world.last_haptic_hand == "/user/hand/right",
            "with the duration, frequency and strength asked, on the hand asked");
    Require(xr::ApplyHaptic(fake::Api(), request, nullptr) == xr::HapticStatus::Applied, "the result is optional");

    world.haptic_result = XR_SESSION_NOT_FOCUSED;
    Require(xr::ApplyHaptic(fake::Api(), request, &result) == xr::HapticStatus::NotFocused &&
        result == XR_SESSION_NOT_FOCUSED,
            "without the focus the runtime takes the call and makes no vibration");
    world.haptic_result = XR_ERROR_RUNTIME_FAILURE;
    Require(xr::ApplyHaptic(fake::Api(), request, &result) == xr::HapticStatus::ApplyFailed &&
        result == XR_ERROR_RUNTIME_FAILURE,
            "a failure is returned, not thrown at the session");
}

void TestInvalidRequests() {
    fake::Reset();
    const xr::HapticRequest good = Request();
    const std::size_t calls = world.calls.size();
    const float kNan = std::numeric_limits<float>::quiet_NaN();
    const auto refused = [&](auto change) {
        xr::HapticRequest request = good;
        change(request);
        return xr::ApplyHaptic(fake::Api(), request, nullptr) == xr::HapticStatus::InvalidInput;
    };
    Require(refused([](xr::HapticRequest& r) { r.amplitude = 0.0f; }) &&
        refused([](xr::HapticRequest& r) { r.amplitude = 1.5f; }) &&
                refused([&](xr::HapticRequest& r) { r.amplitude = kNan; }),
            "a strength of zero, above 1 or not a number is refused");
    Require(refused([](xr::HapticRequest& r) { r.duration = 0; }) &&
        refused([](xr::HapticRequest& r) { r.duration = -5; }),
            "a duration that is not positive is refused");
    Require(refused([](xr::HapticRequest& r) { r.frequency_hz = -1.0f; }) &&
                refused([&](xr::HapticRequest& r) { r.frequency_hz = kNan; }),
            "a frequency below zero or not a number is refused");
    Require(refused([](xr::HapticRequest& r) { r.session = XR_NULL_HANDLE; }) &&
                refused([](xr::HapticRequest& r) { r.action = XR_NULL_HANDLE; }),
            "no session or no action is refused");
    Require(world.calls.size() == calls, "a refused request calls nothing");
}

void TestStop() {
    fake::Reset();
    const xr::HapticRequest request = Request();
    XrResult result = XR_ERROR_RUNTIME_FAILURE;
    Require(xr::StopHaptic(fake::Api(), request, &result) == xr::HapticStatus::Stopped && result == XR_SUCCESS &&
                world.last_haptic_hand == "/user/hand/right",
            "a pulse is stopped on its hand");
    world.haptic_result = XR_ERROR_RUNTIME_FAILURE;
    Require(xr::StopHaptic(fake::Api(), request, nullptr) == xr::HapticStatus::StopFailed, "a failed stop is returned");
    xr::HapticRequest none = request;
    none.action = XR_NULL_HANDLE;
    Require(xr::StopHaptic(fake::Api(), none, nullptr) == xr::HapticStatus::InvalidInput, "no action is refused");
    Require(std::string(xr::HapticStatusName(xr::HapticStatus::NotFocused)) == "not_focused", "the status has a name");
}

}  // namespace

int main() {
    TestApply();
    TestInvalidRequests();
    TestStop();
    std::cout << "[PASS] A pulse reaches the hand asked for, and a refused or failed one stays small.\n";
}
