#pragma once

#include <openxr/openxr.h>

#include <cstdint>

namespace xr {

constexpr std::uint32_t MaximumFramePolicyImages = 32;

enum class FramePhase {
    ReadyToWait,
    ReadyToBegin,
    ReadyToAcquire,
    ImageAcquired,
    ImageReady,
    ViewsLocated,
    ReadyToRelease,
    ReadyToEnd,
    Terminal,
};

enum class FrameAction {
    WaitFrame,
    BeginFrame,
    AcquireImage,
    WaitImage,
    LocateViews,
    RenderStereo,
    ReleaseImage,
    EndFrameWithProjection,
    EndFrameWithoutLayers,
    Terminate,
};

enum class FramePolicyStatus {
    Complete,
    RetryImageWait,
    RenderFailed,
    AlreadyTerminal,
    ActionOutOfOrder,
    SessionLossPending,
    ApiFailure,
    FrameDiscarded,
    InvalidFrameState,
    NonMonotonicDisplayTime,
    InvalidImageCount,
    InvalidImageIndex,
    InvalidViewState,
};

struct FrameCyclePolicy {
    FramePhase phase = FramePhase::ReadyToWait;
    XrTime last_display_time = 0;
    XrTime display_time = 0;
    XrDuration display_period = 0;
    bool has_completed_frame = false;
    bool should_render = false;
    bool submit_projection = false;
    std::uint32_t image_count = 0;
    std::uint32_t image_index = 0;
    std::uint64_t completed_frame_count = 0;
    bool reuse_image = false;         // asked before the frame begins: show the image released last, and draw nothing
    bool reusing = false;             // this frame does
    bool has_released_image = false;  // there is one to show, in this session
};

struct FramePolicyDecision {
    FramePolicyStatus status =
        FramePolicyStatus::ActionOutOfOrder;
    XrResult xr_result = XR_SUCCESS;
    FrameCyclePolicy policy{};
};

FrameAction NextFrameAction(
    const FrameCyclePolicy& policy);

FramePolicyDecision ObserveWaitFrame(
    const FrameCyclePolicy& current,
    XrResult xr_result,
    const XrFrameState& frame_state,
    std::uint32_t image_count);
FramePolicyDecision ObserveBeginFrame(
    const FrameCyclePolicy& current,
    XrResult xr_result);
FramePolicyDecision ObserveAcquireImage(
    const FrameCyclePolicy& current,
    XrResult xr_result,
    std::uint32_t image_index);
FramePolicyDecision ObserveWaitImage(
    const FrameCyclePolicy& current,
    XrResult xr_result);
FramePolicyDecision ObserveLocateViews(
    const FrameCyclePolicy& current,
    XrResult xr_result,
    XrViewStateFlags view_state_flags,
    std::uint32_t view_count);
FramePolicyDecision CompleteStereoRender(
    const FrameCyclePolicy& current,
    bool render_succeeded);
FramePolicyDecision ObserveReleaseImage(
    const FrameCyclePolicy& current,
    XrResult xr_result);
FramePolicyDecision ObserveEndFrame(
    const FrameCyclePolicy& current,
    XrResult xr_result);

const char* FramePolicyStatusName(FramePolicyStatus status);
const char* FrameActionName(FrameAction action);

} // namespace xr
