#include "xr/session_plan.h"

#include <dxgiformat.h>

#include <cstdlib>
#include <iostream>
#include <string>

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        std::exit(1);
    }
}

xr::ViewCapabilityResult CompleteViews() {
    xr::ViewCapabilityResult result{};
    result.status = xr::ViewCapabilityStatus::Complete;
    result.xr_result = XR_SUCCESS;
    result.view_count = 2;
    result.blend_mode_count = 2;
    result.blend_modes[0] = XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
    result.blend_modes[1] = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    for (std::uint32_t index = 0; index < result.view_count; ++index) {
        XrViewConfigurationView& view = result.views[index];
        view.type = XR_TYPE_VIEW_CONFIGURATION_VIEW;
        view.recommendedImageRectWidth = 2000 + index * 100;
        view.recommendedImageRectHeight = 2100 + index * 100;
        view.maxImageRectWidth = 4096;
        view.maxImageRectHeight = 4096;
        view.recommendedSwapchainSampleCount = 1;
        view.maxSwapchainSampleCount = 4;
    }
    return result;
}

xr::SessionCapability CompleteSession() {
    xr::SessionCapability result{};
    result.reference_space_count = 4;
    result.reference_spaces[0] = XR_REFERENCE_SPACE_TYPE_VIEW;
    result.reference_spaces[1] = XR_REFERENCE_SPACE_TYPE_LOCAL;
    result.reference_spaces[2] = XR_REFERENCE_SPACE_TYPE_STAGE;
    result.reference_spaces[3] = XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR;
    result.swapchain_format_count = 3;
    result.swapchain_formats[0] = DXGI_FORMAT_B8G8R8A8_UNORM;
    result.swapchain_formats[1] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    result.swapchain_formats[2] = DXGI_FORMAT_R16G16B16A16_FLOAT;
    return result;
}

} // namespace

int main() {
    using namespace xr;

    auto views = CompleteViews();
    auto session = CompleteSession();
    const SessionPlan complete =
        BuildSessionPlan(views, session, 4096, 4096);
    Require(complete.status == SessionPlanStatus::Complete &&
                complete.base_space == XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR &&
                complete.color_format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB &&
                complete.color_format_srgb &&
                complete.environment_blend_mode ==
                    XR_ENVIRONMENT_BLEND_MODE_OPAQUE &&
                complete.eye_width == 2100 &&
                complete.eye_height == 2200 && complete.array_size == 2 &&
                complete.sample_count == 1,
            "complete capabilities produce a deterministic stereo plan");

    // The game draws each eye at a size of its own: the images are that size, so nothing is resampled on the way, and
    // frame generation finds the game's own motion vectors pixel for pixel.
    const auto drawn = BuildSessionPlan(views, session, 4096, 4096, 1720, 1440);
    Require(drawn.status == SessionPlanStatus::Complete && drawn.eye_width == 1720 && drawn.eye_height == 1440,
            "the eyes take the size that the game draws them at");
    Require(drawn.headset_width == 2100 && drawn.headset_height == 2200 && complete.headset_width == 2100 &&
                complete.headset_height == 2200,
            "the plan still says what the headset would have taken, to compare with what it gets");
    const auto huge = BuildSessionPlan(views, session, 4096, 4096, 5000, 1440);
    Require(huge.eye_width == 2100 && huge.eye_height == 2200, "a size beyond what the headset can take keeps its own");
    const auto none = BuildSessionPlan(views, session, 4096, 4096, 0, 0);
    Require(none.eye_width == 2100 && none.eye_height == 2200, "without a size from the game, the headset's own");

    session.reference_space_count = 3;
    const auto stage = BuildSessionPlan(views, session, 4096, 4096);
    Require(stage.status == SessionPlanStatus::Complete &&
                stage.base_space == XR_REFERENCE_SPACE_TYPE_STAGE,
            "stage is preferred when local-floor is unavailable");

    session.reference_space_count = 2;
    const auto local = BuildSessionPlan(views, session, 4096, 4096);
    Require(local.status == SessionPlanStatus::Complete &&
                local.base_space == XR_REFERENCE_SPACE_TYPE_LOCAL,
            "local is the final supported base-space fallback");

    session = CompleteSession();
    session.swapchain_format_count = 1;
    session.swapchain_formats[0] = DXGI_FORMAT_B8G8R8A8_UNORM;
    const auto linear = BuildSessionPlan(views, session, 4096, 4096);
    Require(linear.status == SessionPlanStatus::Complete &&
                linear.color_format == DXGI_FORMAT_B8G8R8A8_UNORM &&
                !linear.color_format_srgb,
            "a supported linear color format is an explicit fallback");

    views = CompleteViews();
    views.blend_mode_count = 2;
    views.blend_modes[0] = XR_ENVIRONMENT_BLEND_MODE_ADDITIVE;
    views.blend_modes[1] = XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
    const auto alpha = BuildSessionPlan(
        views, CompleteSession(), 4096, 4096);
    Require(alpha.status == SessionPlanStatus::Complete &&
                alpha.environment_blend_mode ==
                    XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND,
            "alpha blend is preferred when opaque is unavailable");
    views.blend_mode_count = 1;
    const auto additive = BuildSessionPlan(
        views, CompleteSession(), 4096, 4096);
    Require(additive.status == SessionPlanStatus::Complete &&
                additive.environment_blend_mode ==
                    XR_ENVIRONMENT_BLEND_MODE_ADDITIVE,
            "additive is the final supported blend fallback");
    views.blend_modes[0] = XR_ENVIRONMENT_BLEND_MODE_MAX_ENUM;
    Require(BuildSessionPlan(
                views, CompleteSession(), 4096, 4096).status ==
                SessionPlanStatus::EnvironmentBlendModeUnavailable,
            "unknown-only blend capability fails closed");
    views = CompleteViews();

    session = CompleteSession();
    session.reference_spaces[0] = XR_REFERENCE_SPACE_TYPE_LOCAL;
    Require(BuildSessionPlan(views, session, 4096, 4096).status ==
                SessionPlanStatus::ViewSpaceUnavailable,
            "VIEW reference-space support is mandatory");

    session = CompleteSession();
    session.reference_space_count = 1;
    Require(BuildSessionPlan(views, session, 4096, 4096).status ==
                SessionPlanStatus::BaseSpaceUnavailable,
            "a stable base reference space is mandatory");

    session = CompleteSession();
    session.swapchain_format_count = 1;
    session.swapchain_formats[0] = DXGI_FORMAT_D24_UNORM_S8_UINT;
    Require(BuildSessionPlan(views, session, 4096, 4096).status ==
                SessionPlanStatus::ColorFormatUnavailable,
            "unsupported color-only capability fails closed");

    session = CompleteSession();
    views.views[0].recommendedImageRectWidth = 5000;
    Require(BuildSessionPlan(views, session, 4096, 4096).status ==
                SessionPlanStatus::InvalidViewGeometry,
            "recommended geometry cannot exceed its eye maximum");

    views = CompleteViews();
    views.views[0].maxImageRectWidth = 2050;
    Require(BuildSessionPlan(views, session, 4096, 4096).status ==
                SessionPlanStatus::NoCommonViewExtent,
            "both array layers must support one common extent");

    views = CompleteViews();
    Require(BuildSessionPlan(views, session, 2048, 4096).status ==
                SessionPlanStatus::NoCommonViewExtent,
            "system swapchain dimension limits are enforced");

    views.views[0].maxSwapchainSampleCount = 0;
    Require(BuildSessionPlan(views, session, 4096, 4096).status ==
                SessionPlanStatus::MultisampleUnsupported,
            "sample-count one must be supported by each eye");

    views = CompleteViews();

    session = CompleteSession();
    session.swapchain_format_count = MaximumSwapchainFormats + 1;
    Require(BuildSessionPlan(views, session, 4096, 4096).status ==
                SessionPlanStatus::InvalidCapability,
            "out-of-bounds capability counts are rejected before traversal");

    session = CompleteSession();
    views = CompleteViews();
    views.blend_mode_count = 0;
    Require(BuildSessionPlan(views, session, 4096, 4096).status ==
                SessionPlanStatus::InvalidCapability,
            "empty blend-mode capability is rejected before traversal");
    views.blend_mode_count = MaximumEnvironmentBlendModes + 1;
    Require(BuildSessionPlan(views, session, 4096, 4096).status ==
                SessionPlanStatus::InvalidCapability,
            "out-of-bounds blend-mode count is rejected before traversal");

    Require(std::string(SessionPlanStatusName(
                SessionPlanStatus::Complete)) == "success" &&
                std::string(ReferenceSpaceName(
                    XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR)) == "local_floor" &&
                std::string(EnvironmentBlendModeName(
                    XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND)) == "alpha_blend",
            "telemetry names remain stable");

    std::cout << "[PASS] OpenXR session planning is pure, bounded, and deterministic.\n";
    return 0;
}
