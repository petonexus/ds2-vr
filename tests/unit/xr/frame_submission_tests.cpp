#include "xr/frame_submission.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        std::exit(1);
    }
}

xr::SessionPlan Plan() {
    xr::SessionPlan plan{};
    plan.status = xr::SessionPlanStatus::Complete;
    plan.base_space = XR_REFERENCE_SPACE_TYPE_LOCAL;
    plan.color_format = 29;
    plan.color_format_srgb = true;
    plan.environment_blend_mode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    plan.eye_width = 2064;
    plan.eye_height = 2208;
    plan.array_size = 2;
    plan.sample_count = 1;
    return plan;
}

xr::FrameCyclePolicy FramePolicy(bool submit) {
    xr::FrameCyclePolicy policy{};
    policy.phase = xr::FramePhase::ReadyToEnd;
    policy.display_time = 1'000'000'000;
    policy.display_period = 11'111'111;
    policy.should_render = submit;
    policy.submit_projection = submit;
    policy.image_count = submit ? 3u : 0u;
    policy.image_index = submit ? 1u : 0u;
    return policy;
}

XrView View(float x) {
    XrView view{XR_TYPE_VIEW};
    view.pose.orientation.w = 1.0f;
    view.pose.position.x = x;
    view.fov = {-0.8f, 0.8f, 0.75f, -0.75f};
    return view;
}

void SetSentinel(xr::FrameSubmissionStorage* storage) {
    storage->end_info.layerCount = 99;
    storage->end_info.displayTime = 99;
}

bool HasSentinel(const xr::FrameSubmissionStorage& storage) {
    return storage.end_info.layerCount == 99 &&
        storage.end_info.displayTime == 99;
}

} // namespace

int main() {
    using namespace xr;

    const std::array<XrView, ProjectionLayerEyeCount> views{
        View(-0.032f), View(0.032f)};
    ProjectionLayerStorage layer{};
    Require(BuildStereoProjectionLayer(
                reinterpret_cast<XrSpace>(std::uintptr_t{0x1000}),
                reinterpret_cast<XrSwapchain>(std::uintptr_t{0x2000}),
                2064, 2208, views, &layer) ==
                ProjectionLayerStatus::Success,
            "projection layer fixture builds");

    FrameSubmissionStorage submission{};
    auto status = BuildFrameSubmission(
        Plan(), FramePolicy(true), &layer, &submission);
    Require(status == FrameSubmissionStatus::Success &&
                submission.end_info.type == XR_TYPE_FRAME_END_INFO &&
                submission.end_info.next == nullptr &&
                submission.end_info.displayTime == 1'000'000'000 &&
                submission.end_info.environmentBlendMode ==
                    XR_ENVIRONMENT_BLEND_MODE_OPAQUE &&
                submission.end_info.layerCount == 1 &&
                submission.end_info.layers == submission.layers.data() &&
                submission.layers[0] ==
                    reinterpret_cast<const XrCompositionLayerBaseHeader*>(
                        &layer.layer),
            "rendered frame references exactly one stable projection layer");

    status = BuildFrameSubmission(
        Plan(), FramePolicy(false), nullptr, &submission);
    Require(status == FrameSubmissionStatus::Success &&
                submission.end_info.layerCount == 0 &&
                submission.end_info.layers == nullptr &&
                submission.layers[0] == nullptr,
            "non-rendered frame submits an explicit zero-layer end");

    SetSentinel(&submission);
    Require(BuildFrameSubmission(
                Plan(), FramePolicy(true), &layer, nullptr) ==
                FrameSubmissionStatus::InvalidInput,
            "null output is rejected");
    auto invalid_plan = Plan();
    invalid_plan.environment_blend_mode =
        XR_ENVIRONMENT_BLEND_MODE_MAX_ENUM;
    Require(BuildFrameSubmission(
                invalid_plan, FramePolicy(true), &layer, &submission) ==
                FrameSubmissionStatus::InvalidPlan &&
                HasSentinel(submission),
            "unknown blend mode is rejected atomically");
    invalid_plan = Plan();
    invalid_plan.array_size = 1;
    Require(BuildFrameSubmission(
                invalid_plan, FramePolicy(true), &layer, &submission) ==
                FrameSubmissionStatus::InvalidPlan,
            "non-stereo plan is rejected");

    auto invalid_frame = FramePolicy(true);
    invalid_frame.phase = FramePhase::ReadyToRelease;
    Require(BuildFrameSubmission(
                Plan(), invalid_frame, &layer, &submission) ==
                FrameSubmissionStatus::InvalidFramePolicy &&
                HasSentinel(submission),
            "submission before image release is rejected atomically");
    invalid_frame = FramePolicy(true);
    invalid_frame.display_time = 0;
    Require(BuildFrameSubmission(
                Plan(), invalid_frame, &layer, &submission) ==
                FrameSubmissionStatus::InvalidFramePolicy,
            "invalid display time is rejected");

    Require(BuildFrameSubmission(
                Plan(), FramePolicy(true), nullptr, &submission) ==
                FrameSubmissionStatus::InvalidProjectionLayer &&
                HasSentinel(submission),
            "projection submission requires layer storage");
    auto invalid_render_frame = FramePolicy(true);
    invalid_render_frame.image_index = invalid_render_frame.image_count;
    Require(BuildFrameSubmission(
                Plan(), invalid_render_frame, &layer, &submission) ==
                FrameSubmissionStatus::InvalidProjectionLayer,
            "projection submission requires a valid runtime image index");
    layer.views[1].subImage.imageArrayIndex = 0;
    Require(BuildFrameSubmission(
                Plan(), FramePolicy(true), &layer, &submission) ==
                FrameSubmissionStatus::InvalidProjectionLayer &&
                HasSentinel(submission),
            "duplicate eye array slice is rejected atomically");

    Require(std::string(FrameSubmissionStatusName(
                FrameSubmissionStatus::InvalidProjectionLayer)) ==
                "invalid_projection_layer",
            "frame-submission telemetry names remain stable");

    const auto space = reinterpret_cast<XrSpace>(std::uintptr_t{0x1100});
    const auto chain = reinterpret_cast<XrSwapchain>(std::uintptr_t{0x2200});
    XrCompositionLayerQuad quad{};
    const QuadPlane plane{{{0, 0.6f, 0, 0.8f}, {1, 1.7f, -2.5f}}, 2.4f, 1};
    auto flat = plane, unplaced = plane;
    flat.height = 0;
    unplaced.pose.orientation = {};
    Require(BuildQuadSubmission(Plan(), FramePolicy(true), space, chain, plane, quad, submission) ==
                FrameSubmissionStatus::Success && submission.end_info.layerCount == 1 &&
                submission.layers[0] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad) &&
                quad.type == XR_TYPE_COMPOSITION_LAYER_QUAD && quad.space == space &&
                quad.eyeVisibility == XR_EYE_VISIBILITY_BOTH && quad.subImage.swapchain == chain &&
                quad.subImage.imageArrayIndex == 0 && quad.subImage.imageRect.extent.width == 2064 &&
                quad.subImage.imageRect.extent.height == 2208 && quad.pose.position.x == 1 && quad.pose.position.z == -2.5f && quad.pose.orientation.y == 0.6f &&
                quad.size.width == 2.4f && quad.size.height == 1,
            "a plane submits exactly one quad where it stands, and the first image slice to both eyes");
    auto bordered = Plan();
    bordered.border_x = 516, bordered.border_y = 138;
    Require(BuildQuadSubmission(bordered, FramePolicy(true), space, chain, plane, quad, submission) == FrameSubmissionStatus::Success &&
                quad.subImage.imageRect.offset.x == 516 && quad.subImage.imageRect.offset.y == 138 &&
                quad.subImage.imageRect.extent.width == 2064 && quad.subImage.imageRect.extent.height == 2208,
            "a flat screen shows the picture inside the border and nothing of the border");

    // The same with more pixels in the image than the picture has: the same part of it.
    bordered.image_width = (bordered.eye_width + 2 * bordered.border_x) * 3 / 2, bordered.image_height = (bordered.eye_height + 2 * bordered.border_y) * 3 / 2;
    Require(BuildQuadSubmission(bordered, FramePolicy(true), space, chain, plane, quad, submission) == FrameSubmissionStatus::Success &&
                quad.subImage.imageRect.offset.x == 774 && quad.subImage.imageRect.offset.y == 207 &&
                quad.subImage.imageRect.extent.width == static_cast<std::int32_t>(bordered.eye_width * 3 / 2) &&
                quad.subImage.imageRect.extent.height == static_cast<std::int32_t>(bordered.eye_height * 3 / 2),
            "a flat screen shows the same part of a larger image");
    Require(BuildQuadSubmission(Plan(), FramePolicy(false), space, chain, plane, quad, submission) ==
                FrameSubmissionStatus::Success && submission.end_info.layerCount == 0,
            "a missed plane submits no layer");
    SetSentinel(&submission);
    Require(BuildQuadSubmission(Plan(), FramePolicy(true), space, chain, flat, quad, submission) ==
                FrameSubmissionStatus::InvalidQuad &&
                BuildQuadSubmission(Plan(), FramePolicy(true), space, chain, unplaced, quad, submission) ==
                FrameSubmissionStatus::InvalidQuad && HasSentinel(submission),
            "a plane with invalid placement does not replace a submitted layer");

    // The overlays: small pictures from swapchains of their own, over the eyes' picture, in list order.
    ProjectionLayerStorage whole{};
    Require(BuildStereoProjectionLayer(space, reinterpret_cast<XrSwapchain>(std::uintptr_t{0x2000}), 2064, 2208, views,
                                       &whole) == ProjectionLayerStatus::Success,
            "a whole projection layer builds for the overlays");
    const auto projection = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&whole.layer);
    const auto subtitles = reinterpret_cast<XrSwapchain>(std::uintptr_t{0x3300});
    const auto wrist = reinterpret_cast<XrSwapchain>(std::uintptr_t{0x3400});
    const OverlayLayer under{subtitles, {{{0, 0.6f, 0, 0.8f}, {0.1f, 1.3f, -1.5f}}, 0.9f, 0.15f}, 768, 128};
    const OverlayLayer panel{wrist, {{{0, 0, 0, 1}, {-0.3f, 1.2f, -0.4f}}, 0.12f, 0.08f}, 256, 192};
    const std::array<OverlayLayer, 2> both{under, panel};

    Require(BuildFrameSubmission(Plan(), FramePolicy(true), &whole, &submission, {both.data(), 1}) ==
                    FrameSubmissionStatus::Success &&
                submission.end_info.layerCount == 2 && submission.end_info.layers == submission.layers.data() &&
                submission.layers[0] == projection &&
                submission.layers[1] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.overlays[0]),
            "an overlay follows the projection layer, to be drawn over it");
    const XrCompositionLayerQuad& first = submission.overlays[0];
    Require(first.type == XR_TYPE_COMPOSITION_LAYER_QUAD && first.next == nullptr && first.space == space &&
                first.layerFlags == XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT &&
                first.eyeVisibility == XR_EYE_VISIBILITY_BOTH && first.subImage.swapchain == subtitles &&
                first.subImage.imageArrayIndex == 0 && first.subImage.imageRect.offset.x == 0 &&
                first.subImage.imageRect.offset.y == 0 && first.subImage.imageRect.extent.width == 768 &&
                first.subImage.imageRect.extent.height == 128,
            "the overlay blends by the alpha of its picture, premultiplied, shows its whole image to both eyes, and is not the size of the eyes'");
    Require(first.pose.position.x == 0.1f && first.pose.position.y == 1.3f && first.pose.position.z == -1.5f &&
                first.pose.orientation.y == 0.6f && first.size.width == 0.9f && first.size.height == 0.15f,
            "the overlay stands where its plane is");

    Require(BuildFrameSubmission(Plan(), FramePolicy(true), &whole, &submission, both) == FrameSubmissionStatus::Success &&
                submission.end_info.layerCount == 3 && submission.layers[0] == projection &&
                submission.layers[1] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.overlays[0]) &&
                submission.layers[2] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.overlays[1]),
            "two overlays follow the projection layer in list order");
    const XrCompositionLayerQuad& second = submission.overlays[1];
    Require(submission.overlays[0].subImage.swapchain == subtitles && submission.overlays[0].size.width == 0.9f &&
                second.type == XR_TYPE_COMPOSITION_LAYER_QUAD && second.space == space &&
                second.layerFlags == XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT &&
                second.eyeVisibility == XR_EYE_VISIBILITY_BOTH && second.subImage.swapchain == wrist &&
                second.subImage.imageRect.extent.width == 256 && second.subImage.imageRect.extent.height == 192 &&
                second.pose.position.x == -0.3f && second.size.width == 0.12f && second.size.height == 0.08f,
            "each overlay keeps its own swapchain, size and place");
    auto elsewhere = both;
    elsewhere[1].space = reinterpret_cast<XrSpace>(std::uintptr_t{0x7711});
    Require(BuildFrameSubmission(Plan(), FramePolicy(true), &whole, &submission, elsewhere) == FrameSubmissionStatus::Success &&
                submission.overlays[0].space == space && submission.overlays[1].space == elsewhere[1].space,
            "an overlay that names a space stands in that one");

    Require(BuildFrameSubmission(Plan(), FramePolicy(true), &whole, &submission) == FrameSubmissionStatus::Success &&
                submission.end_info.layerCount == 1 && submission.layers[0] == projection &&
                submission.layers[1] == nullptr && submission.layers[2] == nullptr,
            "without an overlay the frame has the projection layer alone");

    // Each one that cannot be shown leaves itself out, whichever it is, and the other is shown.
    OverlayLayer broken[8] = {under, under, under, under, under, under, under, under};
    broken[0].swapchain = XR_NULL_HANDLE;
    broken[1].width = 0;
    broken[2].height = 0;
    broken[3].plane.height = 0;
    broken[4].plane.width = std::numeric_limits<float>::infinity();
    broken[5].plane.pose.position.y = std::numeric_limits<float>::quiet_NaN();
    broken[6].plane.pose.orientation = {};
    broken[7].width = 0x80000000u;
    for (const OverlayLayer& bad : broken) {
        SetSentinel(&submission);
        Require(BuildFrameSubmission(Plan(), FramePolicy(true), &whole, &submission, {&bad, 1}) ==
                        FrameSubmissionStatus::Success && submission.end_info.layerCount == 1 &&
                    submission.layers[1] == nullptr,
                "an overlay that cannot be shown leaves the projection layer alone");
        const std::array<OverlayLayer, 2> bad_first{bad, panel}, bad_last{under, bad};
        Require(BuildFrameSubmission(Plan(), FramePolicy(true), &whole, &submission, bad_first) ==
                        FrameSubmissionStatus::Success && submission.end_info.layerCount == 2 &&
                    submission.layers[1] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.overlays[0]) &&
                    submission.layers[2] == nullptr && submission.overlays[0].subImage.swapchain == wrist,
                "the overlay after one that cannot be shown is shown, first");
        Require(BuildFrameSubmission(Plan(), FramePolicy(true), &whole, &submission, bad_last) ==
                        FrameSubmissionStatus::Success && submission.end_info.layerCount == 2 &&
                    submission.layers[1] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.overlays[0]) &&
                    submission.layers[2] == nullptr && submission.overlays[0].subImage.swapchain == subtitles,
                "the overlay before one that cannot be shown is shown");
    }
    const std::array<OverlayLayer, 2> neither{broken[1], broken[5]};
    Require(BuildFrameSubmission(Plan(), FramePolicy(true), &whole, &submission, neither) == FrameSubmissionStatus::Success &&
                submission.end_info.layerCount == 1,
            "two overlays that cannot be shown leave the projection layer alone");

    std::array<OverlayLayer, MaximumOverlays + 1> crowd;
    crowd.fill(under);
    crowd[1] = panel;
    Require(BuildFrameSubmission(Plan(), FramePolicy(true), &whole, &submission, crowd) == FrameSubmissionStatus::Success &&
                submission.end_info.layerCount == 1 + MaximumOverlays,
            "no more overlays are shown than the submission has room for");

    // The soft edge behind the eyes: before their picture and opaque, and the overlays still over both.
    const auto soft = reinterpret_cast<XrSwapchain>(std::uintptr_t{0x3500});
    const OverlayLayer behind{soft, {{{0, 0, 0, 1}, {0, 1.6f, -20}}, 188, 148}, 512, 512};
    const auto back = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.under);
    Require(BuildFrameSubmission(Plan(), FramePolicy(true), &whole, &submission, crowd, &behind) == FrameSubmissionStatus::Success &&
                submission.end_info.layerCount == 2 + MaximumOverlays && submission.layers[0] == back &&
                submission.layers[1] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.eyes) &&
                submission.layers[2] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.overlays[0]) &&
                submission.layers.back() == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.overlays.back()),
            "the backdrop goes first, then the eyes, then every overlay");
    Require(submission.eyes.type == whole.layer.type && submission.eyes.space == space && submission.eyes.views == whole.layer.views &&
                submission.eyes.viewCount == whole.layer.viewCount && whole.layer.layerFlags == 0 &&
                submission.eyes.layerFlags == XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT,
            "the eyes' picture is the same one, and leaves open what it does not cover");
    Require(submission.under.type == XR_TYPE_COMPOSITION_LAYER_QUAD && submission.under.layerFlags == 0 &&
                submission.under.space == space && submission.under.eyeVisibility == XR_EYE_VISIBILITY_BOTH &&
                submission.under.subImage.swapchain == soft && submission.under.size.width == 188,
            "the backdrop is opaque, for both eyes, in the space of the eyes' picture");
    for (const OverlayLayer& bad : broken)
        Require(BuildFrameSubmission(Plan(), FramePolicy(true), &whole, &submission, both, &bad) == FrameSubmissionStatus::Success &&
                    submission.end_info.layerCount == 3 && submission.layers[0] == projection && !submission.layers[3],
                "a backdrop that cannot be shown costs neither the eyes nor an overlay");
    Require(BuildFrameSubmission(Plan(), FramePolicy(false), nullptr, &submission, {}, &behind) == FrameSubmissionStatus::Success &&
                submission.end_info.layerCount == 0 && !submission.end_info.layers && !submission.layers[0],
            "a frame with no picture has no backdrop either");

    // The subtitles, the wrist's three parts and the panel: five at once, each over the ones before it.
    std::array<OverlayLayer, 5> five;
    for (std::size_t i = 0; i < five.size(); ++i) {
        five[i] = under;
        five[i].swapchain = reinterpret_cast<XrSwapchain>(std::uintptr_t{0x4000 + i});
    }
    Require(BuildFrameSubmission(Plan(), FramePolicy(true), &whole, &submission, five) == FrameSubmissionStatus::Success &&
                submission.end_info.layerCount == 6 && submission.layers[5] ==
                    reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.overlays[4]) &&
                submission.overlays[0].subImage.swapchain == five[0].swapchain &&
                submission.overlays[4].subImage.swapchain == five[4].swapchain,
            "five overlays follow the projection layer, the fifth last");

    Require(BuildFrameSubmission(Plan(), FramePolicy(false), &whole, &submission, both) == FrameSubmissionStatus::Success &&
                submission.end_info.layerCount == 0 && submission.end_info.layers == nullptr &&
                submission.layers[0] == nullptr && submission.layers[1] == nullptr && submission.layers[2] == nullptr,
            "overlays do not make a frame that shows nothing show something");
    SetSentinel(&submission);
    Require(BuildFrameSubmission(Plan(), FramePolicy(true), nullptr, &submission, both) ==
                    FrameSubmissionStatus::InvalidProjectionLayer && HasSentinel(submission),
            "overlays do not stand in for a missing projection layer");

    // Over the screen of a menu or a scene too: the same overlays, after its quad, in its space.
    Require(BuildQuadSubmission(Plan(), FramePolicy(true), space, chain, plane, quad, submission, five) ==
                    FrameSubmissionStatus::Success && submission.end_info.layerCount == 6 &&
                submission.layers[0] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad) &&
                submission.layers[1] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.overlays[0]) &&
                submission.layers[5] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.overlays[4]) &&
                quad.subImage.swapchain == chain,
            "overlays follow the screen's quad in list order, the quad first");
    Require(submission.overlays[0].space == space && submission.overlays[4].space == space &&
                submission.overlays[0].layerFlags == XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT &&
                submission.overlays[0].eyeVisibility == XR_EYE_VISIBILITY_BOTH &&
                submission.overlays[0].subImage.swapchain == five[0].swapchain &&
                submission.overlays[0].subImage.imageRect.extent.width == 768 &&
                submission.overlays[0].pose.position.x == 0.1f && submission.overlays[0].size.width == 0.9f,
            "an overlay over the screen stands in the screen's space, blends by its alpha and keeps its size and place");
    Require(BuildQuadSubmission(Plan(), FramePolicy(true), space, chain, plane, quad, submission) ==
                    FrameSubmissionStatus::Success && submission.end_info.layerCount == 1 && submission.layers[1] == nullptr,
            "a screen with no overlay has its quad alone");
    for (const OverlayLayer& bad : broken) {
        const std::array<OverlayLayer, 2> mixed{bad, panel};
        Require(BuildQuadSubmission(Plan(), FramePolicy(true), space, chain, plane, quad, submission, mixed) ==
                        FrameSubmissionStatus::Success && submission.end_info.layerCount == 2 &&
                    submission.overlays[0].subImage.swapchain == wrist && submission.layers[2] == nullptr,
                "over the screen, an overlay that cannot be shown leaves itself out and no other");
    }
    // A picture for each eye on that same screen: two quads in one place, the left eye's first, and the overlays after both.
    Require(BuildQuadSubmission(bordered, FramePolicy(true), space, chain, plane, quad, submission, five, true) ==
                    FrameSubmissionStatus::Success && submission.end_info.layerCount == 7 &&
                submission.layers[0] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.under) &&
                submission.layers[1] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad) &&
                submission.layers[2] == reinterpret_cast<const XrCompositionLayerBaseHeader*>(&submission.overlays[0]),
            "a screen with a picture for each eye is two quads, under the overlays");
    const auto& left_quad = submission.under;
    Require(left_quad.eyeVisibility == XR_EYE_VISIBILITY_LEFT && left_quad.subImage.imageArrayIndex == 0 &&
                quad.eyeVisibility == XR_EYE_VISIBILITY_RIGHT && quad.subImage.imageArrayIndex == 1 &&
                left_quad.subImage.swapchain == chain && left_quad.space == space && left_quad.layerFlags == quad.layerFlags &&
                left_quad.pose.position.z == quad.pose.position.z && left_quad.size.width == quad.size.width &&
                left_quad.subImage.imageRect.offset.x == 774 && quad.subImage.imageRect.offset.x == 774,
            "each eye sees its own slice, on the same screen in the same place");
    Require(BuildQuadSubmission(Plan(), FramePolicy(true), space, chain, plane, quad, submission) ==
                    FrameSubmissionStatus::Success && submission.end_info.layerCount == 1 && quad.eyeVisibility == XR_EYE_VISIBILITY_BOTH &&
                quad.subImage.imageArrayIndex == 0, "and one picture for both is one quad again");
    std::array<OverlayLayer, MaximumOverlays + 1> over_crowd;
    over_crowd.fill(under);
    Require(BuildQuadSubmission(Plan(), FramePolicy(true), space, chain, plane, quad, submission, over_crowd) ==
                    FrameSubmissionStatus::Success && submission.end_info.layerCount == 1 + MaximumOverlays,
            "over the screen, no more overlays are shown than the submission has room for");
    Require(BuildQuadSubmission(Plan(), FramePolicy(true), space, chain, plane, quad, submission, over_crowd, true) ==
                    FrameSubmissionStatus::Success && submission.end_info.layerCount == submission.layers.size(),
            "nor over one with a picture for each eye");
    Require(BuildQuadSubmission(Plan(), FramePolicy(false), space, chain, plane, quad, submission, five) ==
                    FrameSubmissionStatus::Success && submission.end_info.layerCount == 0 && submission.layers[0] == nullptr &&
                    submission.end_info.layers == nullptr,
            "overlays do not make a missed screen show something");
    SetSentinel(&submission);
    Require(BuildQuadSubmission(Plan(), FramePolicy(true), space, chain, flat, quad, submission, five) ==
                    FrameSubmissionStatus::InvalidQuad && HasSentinel(submission),
            "overlays do not stand in for a screen that cannot be placed");

    std::cout << "[PASS] OpenXR frame submission is plan-bound, release-gated, and zero-layer-safe.\n";
    return 0;
}
