#pragma once

#include "xr/frame_cycle.h"
#include "xr/projection_layer.h"
#include "xr/session_plan.h"

#include <array>
#include <span>

namespace xr {

enum class FrameSubmissionStatus {
    Success,
    InvalidInput,
    InvalidPlan,
    InvalidFramePolicy,
    InvalidProjectionLayer,
    InvalidQuad,
};

// A flat picture that stands in the session's space and shows its front to +Z of its pose. In metres.
struct QuadPlane {
    XrPosef pose;
    float width, height;
};

// Pictures that can stand over the eyes' own at once.
constexpr std::size_t MaximumOverlays = 8;

// A small picture over the eyes' own, from a swapchain of one image that is exactly `width` by `height`.
struct OverlayLayer {
    XrSwapchain swapchain;
    QuadPlane plane;
    std::uint32_t width, height;
    bool as_sent = false;            // see KeepAsSent in session.h
    XrSpace space = XR_NULL_HANDLE;  // none: the space of the layer it goes over
};

struct FrameSubmissionStorage {
    // What stands behind the eyes' picture, if anything, the picture, then the overlays. On a screen with a picture for each eye, the
    // left eye's takes the place behind.
    std::array<const XrCompositionLayerBaseHeader*, 2 + MaximumOverlays> layers{};
    XrCompositionLayerQuad under{};
    XrCompositionLayerProjection eyes{};  // the projection layer as it goes over `under`
    std::array<XrCompositionLayerQuad, MaximumOverlays> overlays{};
    XrFrameEndInfo end_info{XR_TYPE_FRAME_END_INFO};

    FrameSubmissionStorage() = default;
    FrameSubmissionStorage(const FrameSubmissionStorage&) = delete;
    FrameSubmissionStorage& operator=(
        const FrameSubmissionStorage&) = delete;
    FrameSubmissionStorage(FrameSubmissionStorage&&) = delete;
    FrameSubmissionStorage& operator=(
        FrameSubmissionStorage&&) = delete;
};

// Overlays ride on the projection layer, in its space and after it, in list order, so that each is drawn over the ones
// before. One that cannot be placed leaves itself out and no other, and so does a frame with no projection layer: a
// picture over the world never costs the frame. Past the first MaximumOverlays that can be shown, the rest are ignored.
// `under` goes before the projection layer, opaque: it shows only where the eyes' picture does not reach. The eyes' layer then
// asks for its alpha. Their picture has alpha 1 everywhere, so it hides as much as before, but a compositor that paints the
// outside of an opaque layer black, as the simulator does, leaves that outside open.
FrameSubmissionStatus BuildFrameSubmission(
    const SessionPlan& plan,
    const FrameCyclePolicy& frame_policy,
    const ProjectionLayerStorage* projection_layer,
    FrameSubmissionStorage* output,
    std::span<const OverlayLayer> overlays = {},
    const OverlayLayer* under = nullptr);

// Whether a picture of `width` by `height` can stand in `plane`: a finite size and a placed pose.
bool IsValidOverlay(const QuadPlane& plane, std::uint32_t width, std::uint32_t height);

// A screen that stands in `space`. The overlays follow its quad in that space, as they follow the projection layer above. `each`: two
// screens in one place, slice zero for the left eye and slice one for the right, instead of slice zero for both.
FrameSubmissionStatus BuildQuadSubmission(const SessionPlan& plan, const FrameCyclePolicy& policy,
    XrSpace space, XrSwapchain swapchain, const QuadPlane& plane, XrCompositionLayerQuad& quad, FrameSubmissionStorage& output,
    std::span<const OverlayLayer> overlays = {}, bool each = false);

const char* FrameSubmissionStatusName(
    FrameSubmissionStatus status);

} // namespace xr
