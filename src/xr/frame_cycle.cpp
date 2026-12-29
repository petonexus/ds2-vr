#include "xr/frame_cycle.h"

namespace xr {
namespace {

FramePolicyDecision Failure(
    const FrameCyclePolicy& current,
    FramePolicyStatus status,
    XrResult xr_result = XR_SUCCESS) {
    FramePolicyDecision decision{};
    decision.status = status;
    decision.xr_result = xr_result;
    decision.policy = current;
    return decision;
}

FramePolicyDecision Terminal(
    const FrameCyclePolicy& current,
    FramePolicyStatus status,
    XrResult xr_result) {
    FramePolicyDecision decision =
        Failure(current, status, xr_result);
    decision.policy.phase = FramePhase::Terminal;
    decision.policy.submit_projection = false;
    return decision;
}

FramePolicyDecision Success(
    const FrameCyclePolicy& policy) {
    FramePolicyDecision decision{};
    decision.status = FramePolicyStatus::Complete;
    decision.policy = policy;
    return decision;
}

bool HasViewFlag(XrViewStateFlags flags, XrViewStateFlags wanted) {
    return (flags & wanted) == wanted;
}

} // namespace

FrameAction NextFrameAction(
    const FrameCyclePolicy& policy) {
    switch (policy.phase) {
    case FramePhase::ReadyToWait:
        return FrameAction::WaitFrame;
    case FramePhase::ReadyToBegin:
        return FrameAction::BeginFrame;
    case FramePhase::ReadyToAcquire:
        return FrameAction::AcquireImage;
    case FramePhase::ImageAcquired:
        return FrameAction::WaitImage;
    case FramePhase::ImageReady:
        return FrameAction::LocateViews;
    case FramePhase::ViewsLocated:
        return FrameAction::RenderStereo;
    case FramePhase::ReadyToRelease:
        return FrameAction::ReleaseImage;
    case FramePhase::ReadyToEnd:
        return policy.submit_projection
            ? FrameAction::EndFrameWithProjection
            : FrameAction::EndFrameWithoutLayers;
    case FramePhase::Terminal:
        return FrameAction::Terminate;
    }
    return FrameAction::Terminate;
}

FramePolicyDecision ObserveWaitFrame(
    const FrameCyclePolicy& current,
    XrResult xr_result,
    const XrFrameState& frame_state,
    std::uint32_t image_count) {
    if (current.phase == FramePhase::Terminal) {
        return Failure(current, FramePolicyStatus::AlreadyTerminal);
    }
    if (current.phase != FramePhase::ReadyToWait) {
        return Failure(current, FramePolicyStatus::ActionOutOfOrder);
    }
    if (xr_result == XR_SESSION_LOSS_PENDING) {
        return Terminal(
            current, FramePolicyStatus::SessionLossPending, xr_result);
    }
    if (xr_result != XR_SUCCESS) {
        return Terminal(
            current, FramePolicyStatus::ApiFailure, xr_result);
    }
    if (frame_state.type != XR_TYPE_FRAME_STATE ||
        frame_state.predictedDisplayPeriod <= 0 ||
        (frame_state.shouldRender != XR_FALSE &&
         frame_state.shouldRender != XR_TRUE)) {
        return Terminal(
            current, FramePolicyStatus::InvalidFrameState,
            XR_ERROR_VALIDATION_FAILURE);
    }
    if (current.has_completed_frame &&
        frame_state.predictedDisplayTime <= current.last_display_time) {
        return Terminal(
            current, FramePolicyStatus::NonMonotonicDisplayTime,
            XR_ERROR_TIME_INVALID);
    }
    const bool should_render = frame_state.shouldRender == XR_TRUE;
    if (should_render &&
        (image_count == 0 || image_count > MaximumFramePolicyImages)) {
        return Terminal(
            current, FramePolicyStatus::InvalidImageCount,
            XR_ERROR_VALIDATION_FAILURE);
    }

    FrameCyclePolicy next = current;
    next.phase = FramePhase::ReadyToBegin;
    next.display_time = frame_state.predictedDisplayTime;
    next.display_period = frame_state.predictedDisplayPeriod;
    next.should_render = should_render;
    next.submit_projection = false;
    next.image_count = should_render ? image_count : 0;
    next.image_index = 0;
    return Success(next);
}

FramePolicyDecision ObserveBeginFrame(
    const FrameCyclePolicy& current,
    XrResult xr_result) {
    if (current.phase == FramePhase::Terminal) {
        return Failure(current, FramePolicyStatus::AlreadyTerminal);
    }
    if (current.phase != FramePhase::ReadyToBegin) {
        return Failure(current, FramePolicyStatus::ActionOutOfOrder);
    }
    if (xr_result == XR_SESSION_LOSS_PENDING) {
        return Terminal(
            current, FramePolicyStatus::SessionLossPending, xr_result);
    }
    if (xr_result != XR_SUCCESS && xr_result != XR_FRAME_DISCARDED) {
        return Terminal(
            current, FramePolicyStatus::ApiFailure, xr_result);
    }
    FrameCyclePolicy next = current;
    // An image is shown again only when one was given back before: the layer names the swapchain, not an image.
    next.reusing = current.should_render && current.reuse_image && current.has_released_image;
    next.phase = !current.should_render ? FramePhase::ReadyToEnd
        : next.reusing                  ? FramePhase::ImageReady
                                        : FramePhase::ReadyToAcquire;
    FramePolicyDecision decision = Success(next);
    if (xr_result == XR_FRAME_DISCARDED) {
        decision.status = FramePolicyStatus::FrameDiscarded;
        decision.xr_result = xr_result;
    }
    return decision;
}

FramePolicyDecision ObserveAcquireImage(
    const FrameCyclePolicy& current,
    XrResult xr_result,
    std::uint32_t image_index) {
    if (current.phase == FramePhase::Terminal) {
        return Failure(current, FramePolicyStatus::AlreadyTerminal);
    }
    if (current.phase != FramePhase::ReadyToAcquire) {
        return Failure(current, FramePolicyStatus::ActionOutOfOrder);
    }
    if (xr_result == XR_SESSION_LOSS_PENDING) {
        return Terminal(
            current, FramePolicyStatus::SessionLossPending, xr_result);
    }
    if (xr_result != XR_SUCCESS) {
        FrameCyclePolicy next = current;
        next.phase = FramePhase::ReadyToEnd;
        next.submit_projection = false;
        FramePolicyDecision decision = Success(next);
        decision.status = FramePolicyStatus::ApiFailure;
        decision.xr_result = xr_result;
        return decision;
    }
    if (image_index >= current.image_count) {
        return Terminal(
            current, FramePolicyStatus::InvalidImageIndex,
            XR_ERROR_INDEX_OUT_OF_RANGE);
    }
    FrameCyclePolicy next = current;
    next.phase = FramePhase::ImageAcquired;
    next.image_index = image_index;
    return Success(next);
}

FramePolicyDecision ObserveWaitImage(
    const FrameCyclePolicy& current,
    XrResult xr_result) {
    if (current.phase == FramePhase::Terminal) {
        return Failure(current, FramePolicyStatus::AlreadyTerminal);
    }
    if (current.phase != FramePhase::ImageAcquired) {
        return Failure(current, FramePolicyStatus::ActionOutOfOrder);
    }
    if (xr_result == XR_TIMEOUT_EXPIRED) {
        return Failure(
            current, FramePolicyStatus::RetryImageWait, xr_result);
    }
    if (xr_result == XR_SESSION_LOSS_PENDING) {
        return Terminal(
            current, FramePolicyStatus::SessionLossPending, xr_result);
    }
    if (xr_result != XR_SUCCESS) {
        return Terminal(
            current, FramePolicyStatus::ApiFailure, xr_result);
    }
    FrameCyclePolicy next = current;
    next.phase = FramePhase::ImageReady;
    return Success(next);
}

FramePolicyDecision ObserveLocateViews(
    const FrameCyclePolicy& current,
    XrResult xr_result,
    XrViewStateFlags view_state_flags,
    std::uint32_t view_count) {
    if (current.phase == FramePhase::Terminal) {
        return Failure(current, FramePolicyStatus::AlreadyTerminal);
    }
    if (current.phase != FramePhase::ImageReady) {
        return Failure(current, FramePolicyStatus::ActionOutOfOrder);
    }
    if (xr_result == XR_SESSION_LOSS_PENDING) {
        return Terminal(
            current, FramePolicyStatus::SessionLossPending, xr_result);
    }
    FrameCyclePolicy next = current;
    // A frame that shows the last image again took none, so it has none to give back.
    const FramePhase without_views = current.reusing ? FramePhase::ReadyToEnd : FramePhase::ReadyToRelease;
    if (xr_result != XR_SUCCESS) {
        next.phase = without_views;
        next.submit_projection = false;
        FramePolicyDecision decision = Success(next);
        decision.status = FramePolicyStatus::ApiFailure;
        decision.xr_result = xr_result;
        return decision;
    }
    if (view_count != 2 ||
        !HasViewFlag(
            view_state_flags, XR_VIEW_STATE_ORIENTATION_VALID_BIT) ||
        !HasViewFlag(
            view_state_flags, XR_VIEW_STATE_POSITION_VALID_BIT)) {
        next.phase = without_views;
        next.submit_projection = false;
        FramePolicyDecision decision = Success(next);
        decision.status = FramePolicyStatus::InvalidViewState;
        decision.xr_result = XR_ERROR_POSE_INVALID;
        return decision;
    }
    next.phase = FramePhase::ViewsLocated;
    return Success(next);
}

FramePolicyDecision CompleteStereoRender(
    const FrameCyclePolicy& current,
    bool render_succeeded) {
    if (current.phase == FramePhase::Terminal) {
        return Failure(current, FramePolicyStatus::AlreadyTerminal);
    }
    if (current.phase != FramePhase::ViewsLocated) {
        return Failure(current, FramePolicyStatus::ActionOutOfOrder);
    }
    FrameCyclePolicy next = current;
    next.phase = current.reusing ? FramePhase::ReadyToEnd : FramePhase::ReadyToRelease;
    next.submit_projection = render_succeeded;
    FramePolicyDecision decision = Success(next);
    if (!render_succeeded) {
        decision.status = FramePolicyStatus::RenderFailed;
    }
    return decision;
}

FramePolicyDecision ObserveReleaseImage(
    const FrameCyclePolicy& current,
    XrResult xr_result) {
    if (current.phase == FramePhase::Terminal) {
        return Failure(current, FramePolicyStatus::AlreadyTerminal);
    }
    if (current.phase != FramePhase::ReadyToRelease) {
        return Failure(current, FramePolicyStatus::ActionOutOfOrder);
    }
    if (xr_result == XR_SESSION_LOSS_PENDING) {
        return Terminal(
            current, FramePolicyStatus::SessionLossPending, xr_result);
    }
    if (xr_result != XR_SUCCESS) {
        return Terminal(
            current, FramePolicyStatus::ApiFailure, xr_result);
    }
    FrameCyclePolicy next = current;
    next.phase = FramePhase::ReadyToEnd;
    next.has_released_image = current.submit_projection;  // an image given back without a picture is not one to show again
    return Success(next);
}

FramePolicyDecision ObserveEndFrame(
    const FrameCyclePolicy& current,
    XrResult xr_result) {
    if (current.phase == FramePhase::Terminal) {
        return Failure(current, FramePolicyStatus::AlreadyTerminal);
    }
    if (current.phase != FramePhase::ReadyToEnd) {
        return Failure(current, FramePolicyStatus::ActionOutOfOrder);
    }
    if (xr_result == XR_SESSION_LOSS_PENDING) {
        return Terminal(
            current, FramePolicyStatus::SessionLossPending, xr_result);
    }
    if (xr_result != XR_SUCCESS) {
        return Terminal(
            current, FramePolicyStatus::ApiFailure, xr_result);
    }
    FrameCyclePolicy next{};
    next.last_display_time = current.display_time;
    next.has_completed_frame = true;
    next.has_released_image = current.has_released_image;
    next.completed_frame_count = current.completed_frame_count + 1;
    return Success(next);
}

const char* FramePolicyStatusName(FramePolicyStatus status) {
    switch (status) {
    case FramePolicyStatus::Complete:
        return "success";
    case FramePolicyStatus::RetryImageWait:
        return "retry_image_wait";
    case FramePolicyStatus::RenderFailed:
        return "render_failed";
    case FramePolicyStatus::AlreadyTerminal:
        return "already_terminal";
    case FramePolicyStatus::ActionOutOfOrder:
        return "action_out_of_order";
    case FramePolicyStatus::SessionLossPending:
        return "session_loss_pending";
    case FramePolicyStatus::ApiFailure:
        return "api_failure";
    case FramePolicyStatus::FrameDiscarded:
        return "frame_discarded";
    case FramePolicyStatus::InvalidFrameState:
        return "invalid_frame_state";
    case FramePolicyStatus::NonMonotonicDisplayTime:
        return "non_monotonic_display_time";
    case FramePolicyStatus::InvalidImageCount:
        return "invalid_image_count";
    case FramePolicyStatus::InvalidImageIndex:
        return "invalid_image_index";
    case FramePolicyStatus::InvalidViewState:
        return "invalid_view_state";
    }
    return "unknown";
}

const char* FrameActionName(FrameAction action) {
    switch (action) {
    case FrameAction::WaitFrame:
        return "wait_frame";
    case FrameAction::BeginFrame:
        return "begin_frame";
    case FrameAction::AcquireImage:
        return "acquire_image";
    case FrameAction::WaitImage:
        return "wait_image";
    case FrameAction::LocateViews:
        return "locate_views";
    case FrameAction::RenderStereo:
        return "render_stereo";
    case FrameAction::ReleaseImage:
        return "release_image";
    case FrameAction::EndFrameWithProjection:
        return "end_frame_with_projection";
    case FrameAction::EndFrameWithoutLayers:
        return "end_frame_without_layers";
    case FrameAction::Terminate:
        return "terminate";
    }
    return "unknown";
}

} // namespace xr
