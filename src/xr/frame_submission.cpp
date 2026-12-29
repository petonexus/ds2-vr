#include "xr/frame_submission.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace xr {
namespace {

bool IsKnownBlendMode(XrEnvironmentBlendMode mode) {
    return mode == XR_ENVIRONMENT_BLEND_MODE_OPAQUE ||
        mode == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND ||
        mode == XR_ENVIRONMENT_BLEND_MODE_ADDITIVE;
}

bool IsValidPlan(const SessionPlan& plan) {
    return plan.status == SessionPlanStatus::Complete &&
        plan.base_space != XR_REFERENCE_SPACE_TYPE_MAX_ENUM &&
        plan.color_format != 0 && plan.eye_width > 0 &&
        plan.eye_height > 0 && plan.array_size == 2 &&
        plan.sample_count == 1 &&
        IsKnownBlendMode(plan.environment_blend_mode);
}

bool IsValidFramePolicy(const FrameCyclePolicy& policy) {
    return policy.phase == FramePhase::ReadyToEnd &&
        policy.display_time > 0 && policy.display_period > 0;
}

bool IsValidProjectionLayer(
    const SessionPlan& plan,
    const FrameCyclePolicy& policy,
    const ProjectionLayerStorage& storage) {
    if (!policy.should_render || policy.image_count == 0 ||
        policy.image_index >= policy.image_count ||
        storage.layer.type != XR_TYPE_COMPOSITION_LAYER_PROJECTION ||
        storage.layer.next != nullptr || storage.layer.space == XR_NULL_HANDLE ||
        storage.layer.viewCount != ProjectionLayerEyeCount ||
        storage.layer.views != storage.views.data()) {
        return false;
    }
    for (std::size_t eye = 0; eye < ProjectionLayerEyeCount; ++eye) {
        const XrCompositionLayerProjectionView& view = storage.views[eye];
        if (view.type != XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW ||
            view.next != nullptr || view.subImage.swapchain == XR_NULL_HANDLE ||
            view.subImage.imageRect.offset.x != 0 ||
            view.subImage.imageRect.offset.y != 0 ||
            view.subImage.imageRect.extent.width !=
                static_cast<std::int32_t>(ImageWidth(plan)) ||
            view.subImage.imageRect.extent.height !=
                static_cast<std::int32_t>(ImageHeight(plan)) ||
            view.subImage.imageArrayIndex != eye) {
            return false;
        }
    }
    return storage.views[0].subImage.swapchain ==
        storage.views[1].subImage.swapchain;
}

void Finish(const SessionPlan& plan, const FrameCyclePolicy& policy, const XrCompositionLayerBaseHeader* layer,
            FrameSubmissionStorage& output, std::span<const XrCompositionLayerBaseHeader* const> over = {}, bool under = false) {
    output.layers = {};
    auto next = output.layers.begin();
    if (layer && under) *next++ = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&output.under);
    *next++ = layer;
    std::copy(over.begin(), over.end(), next);
    auto& end = output.end_info;
    end = {XR_TYPE_FRAME_END_INFO};
    end.displayTime = policy.display_time;
    end.environmentBlendMode = plan.environment_blend_mode;
    end.layerCount = layer ? 1u + under + static_cast<std::uint32_t>(over.size()) : 0u;
    end.layers = layer ? output.layers.data() : nullptr;
}

// A quad of `space` that shows this picture, or false when it cannot be placed.
bool Place(XrSpace space, const OverlayLayer& overlay, XrCompositionLayerFlags flags, XrCompositionLayerQuad& quad) {
    if (overlay.swapchain == XR_NULL_HANDLE || !IsValidOverlay(overlay.plane, overlay.width, overlay.height)) return false;
    quad = {XR_TYPE_COMPOSITION_LAYER_QUAD};
    quad.layerFlags = flags;
    quad.space = overlay.space != XR_NULL_HANDLE ? overlay.space : space;
    quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    quad.subImage.swapchain = overlay.swapchain;
    quad.subImage.imageRect.extent = {static_cast<std::int32_t>(overlay.width), static_cast<std::int32_t>(overlay.height)};
    quad.pose = overlay.plane.pose;
    quad.size = {overlay.plane.width, overlay.plane.height};
    return true;
}

// The overlays that can be shown, as quads of `space` in `output`, and their headers in list order.
std::size_t PlaceOverlays(XrSpace space, std::span<const OverlayLayer> overlays, FrameSubmissionStorage& output,
                          std::array<const XrCompositionLayerBaseHeader*, MaximumOverlays>& over) {
    std::size_t shown = 0;
    for (std::size_t i = 0; i < overlays.size() && shown < MaximumOverlays; ++i) {
        XrCompositionLayerQuad& quad = output.overlays[shown];
        // The picture holds premultiplied alpha.
        if (!Place(space, overlays[i], XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT, quad)) continue;
        over[shown++] = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad);
    }
    return shown;
}

} // namespace

bool IsValidOverlay(const QuadPlane& plane, std::uint32_t width, std::uint32_t height) {
    constexpr auto maximum = static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max());
    return width > 0 && height > 0 && width <= maximum && height <= maximum && std::isfinite(plane.width) &&
        std::isfinite(plane.height) && plane.width > 0 && plane.height > 0 && IsPlaced(plane.pose);
}

FrameSubmissionStatus BuildFrameSubmission(
    const SessionPlan& plan,
    const FrameCyclePolicy& frame_policy,
    const ProjectionLayerStorage* projection_layer,
    FrameSubmissionStorage* output,
    std::span<const OverlayLayer> overlays,
    const OverlayLayer* under) {
    if (output == nullptr) {
        return FrameSubmissionStatus::InvalidInput;
    }
    if (!IsValidPlan(plan)) {
        return FrameSubmissionStatus::InvalidPlan;
    }
    if (!IsValidFramePolicy(frame_policy)) {
        return FrameSubmissionStatus::InvalidFramePolicy;
    }
    if (frame_policy.submit_projection &&
        (projection_layer == nullptr ||
         !IsValidProjectionLayer(plan, frame_policy, *projection_layer))) {
        return FrameSubmissionStatus::InvalidProjectionLayer;
    }

    const auto* layer = frame_policy.submit_projection
        ? reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection_layer->layer) : nullptr;
    std::array<const XrCompositionLayerBaseHeader*, MaximumOverlays> over{};
    const std::size_t shown = layer ? PlaceOverlays(projection_layer->layer.space, overlays, *output, over) : 0;
    const bool behind = layer && under && Place(projection_layer->layer.space, *under, 0, output->under);
    if (behind) {
        output->eyes = projection_layer->layer;
        output->eyes.layerFlags |= XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
        layer = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&output->eyes);
    }
    Finish(plan, frame_policy, layer, *output, {over.data(), shown}, behind);
    return FrameSubmissionStatus::Success;
}

FrameSubmissionStatus BuildQuadSubmission(const SessionPlan& plan, const FrameCyclePolicy& policy,
    XrSpace space, XrSwapchain swapchain, const QuadPlane& plane, XrCompositionLayerQuad& quad, FrameSubmissionStorage& output,
    std::span<const OverlayLayer> overlays, bool each) {
    if (!policy.submit_projection) return BuildFrameSubmission(plan, policy, nullptr, &output);
    if (!IsValidPlan(plan)) return FrameSubmissionStatus::InvalidPlan;
    if (!IsValidFramePolicy(policy)) return FrameSubmissionStatus::InvalidFramePolicy;
    constexpr auto maximum = static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max());
    if (!policy.should_render || policy.image_index >= policy.image_count || !space || !swapchain ||
        plan.eye_width > maximum || plan.eye_height > maximum || !std::isfinite(plane.width) ||
        !std::isfinite(plane.height) || plane.width <= 0 || plane.height <= 0 || !IsPlaced(plane.pose)) return FrameSubmissionStatus::InvalidQuad;

    quad = {XR_TYPE_COMPOSITION_LAYER_QUAD};
    quad.space = space;
    quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    quad.subImage.swapchain = swapchain;
    const auto across = [&](std::uint32_t x) { return static_cast<std::int32_t>(std::uint64_t{x} * ImageWidth(plan) / (plan.eye_width + 2 * plan.border_x)); };
    const auto down = [&](std::uint32_t y) { return static_cast<std::int32_t>(std::uint64_t{y} * ImageHeight(plan) / (plan.eye_height + 2 * plan.border_y)); };
    quad.subImage.imageRect = {{across(plan.border_x), down(plan.border_y)}, {across(plan.eye_width), down(plan.eye_height)}};
    quad.pose = plane.pose;
    quad.size = {plane.width, plane.height};
    if (each) {
        output.under = quad;
        output.under.eyeVisibility = XR_EYE_VISIBILITY_LEFT;
        quad.eyeVisibility = XR_EYE_VISIBILITY_RIGHT;
        quad.subImage.imageArrayIndex = 1;
    }
    std::array<const XrCompositionLayerBaseHeader*, MaximumOverlays> over{};
    const std::size_t shown = PlaceOverlays(space, overlays, output, over);
    Finish(plan, policy, reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad), output, {over.data(), shown}, each);
    return FrameSubmissionStatus::Success;
}


const char* FrameSubmissionStatusName(
    FrameSubmissionStatus status) {
    switch (status) {
    case FrameSubmissionStatus::Success:
        return "success";
    case FrameSubmissionStatus::InvalidInput:
        return "invalid_input";
    case FrameSubmissionStatus::InvalidPlan:
        return "invalid_plan";
    case FrameSubmissionStatus::InvalidFramePolicy:
        return "invalid_frame_policy";
    case FrameSubmissionStatus::InvalidProjectionLayer:
        return "invalid_projection_layer";
    case FrameSubmissionStatus::InvalidQuad:
        return "invalid_quad";
    }
    return "unknown";
}

} // namespace xr
