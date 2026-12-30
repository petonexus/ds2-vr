#include "xr/touch_input.h"

#include "xr/runtime.h"

namespace xr {
namespace {

std::string Failure(const char* what, const char* status, XrResult result) {
    return std::string(what) + ": " + status + " (" + Describe("OpenXR call", result) + ")";
}

}  // namespace

std::unique_ptr<TouchInput> TouchInput::Open(const InputApi& api, XrInstance instance, XrSession session,
                                             XrSpace base_space, std::string& error, bool index) {
    std::unique_ptr<TouchInput> self(new TouchInput(api));
    self->session_ = session;
    self->base_space_ = base_space;

    const ActionStatus created = CreateActionProfile(api, instance, &self->profile_, index);
    if (created != ActionStatus::Ready) {
        error = Failure("the controller actions cannot be created", ActionStatusName(created),
                        self->profile_.xr_result);
        return nullptr;
    }
    const SyncStatus attached = AttachActions(api, session, self->profile_, &self->actions_);
    if (attached != SyncStatus::Attached) {
        error = Failure("the controller actions cannot be attached", SyncStatusName(attached),
                        self->actions_.xr_result);
        return nullptr;
    }
    const SpaceStatus spaces = CreateHandSpaces(api, session, self->profile_, &self->spaces_);
    if (spaces != SpaceStatus::Ready) {
        error = Failure("the controller poses cannot be created", "create_failed", self->spaces_.xr_result);
        return nullptr;
    }
    return self;
}

TouchInput::~TouchInput() {
    DestroyHandSpaces(api_, &spaces_);
    DestroyActionProfile(api_, &profile_);
}

bool TouchInput::Update(XrTime display_time, ControllerFrame& frame, std::string& error) {
    error.clear();
    frame = {};
    const SyncStatus status = SyncInput(api_, profile_, &actions_);
    if (status != SyncStatus::SyncComplete) {
        error = Failure("the controllers cannot be read", SyncStatusName(status), actions_.xr_result);
        return false;
    }
    // Only a plain success is a fresh sample: XR_SESSION_NOT_FOCUSED leaves every input inactive, and
    // XR_SESSION_LOSS_PENDING is the session's to handle.
    ControllerFrame next;
    next.focused = actions_.sync_result == XR_SUCCESS;
    if (next.focused) {
        next.input = actions_.input;
        const XrResult located = LocateHands(api_, spaces_, base_space_, display_time, &next.pose);
        if (XR_FAILED(located)) {
            error = Failure("the controllers cannot be located", "locate_failed", located);
            return false;
        }
    }
    frame = next;
    return true;
}

HapticRequest TouchInput::Request(Hand hand) const {
    HapticRequest request;
    request.session = session_;
    request.action = profile_.actions[static_cast<std::size_t>(Input::Haptic)];
    request.hand_path = profile_.hand_paths[hand];
    return request;
}

bool TouchInput::Pulse(Hand hand, float amplitude, XrDuration duration, float frequency_hz) {
    HapticRequest request = Request(hand);
    request.amplitude = amplitude;
    request.duration = duration;
    request.frequency_hz = frequency_hz;
    return ApplyHaptic(api_, request, nullptr) == HapticStatus::Applied;
}

bool TouchInput::StopPulse(Hand hand) { return StopHaptic(api_, Request(hand), nullptr) == HapticStatus::Stopped; }

}  // namespace xr
