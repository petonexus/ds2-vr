#include "xr/session_plan.h"

#include <dxgiformat.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace xr {
namespace {

bool HasReferenceSpace(
    const SessionCapability& capability,
    XrReferenceSpaceType wanted) {
    const auto end = capability.reference_spaces.begin() +
        static_cast<std::ptrdiff_t>(capability.reference_space_count);
    return std::find(
        capability.reference_spaces.begin(),
        end,
        wanted) != end;
}

bool HasFormat(
    const SessionCapability& capability,
    std::int64_t wanted) {
    const auto end = capability.swapchain_formats.begin() +
        static_cast<std::ptrdiff_t>(capability.swapchain_format_count);
    return std::find(
        capability.swapchain_formats.begin(),
        end,
        wanted) != end;
}

bool HasEnvironmentBlendMode(
    const ViewCapabilityResult& capability,
    XrEnvironmentBlendMode wanted) {
    const auto end = capability.blend_modes.begin() +
        static_cast<std::ptrdiff_t>(capability.blend_mode_count);
    return std::find(capability.blend_modes.begin(), end, wanted) != end;
}

} // namespace

SessionPlan BuildSessionPlan(
    const ViewCapabilityResult& view_capability,
    const SessionCapability& session_capability,
    std::uint32_t system_max_width,
    std::uint32_t system_max_height,
    std::uint32_t drawn_width,
    std::uint32_t drawn_height) {
    SessionPlan plan{};
    if (view_capability.status != ViewCapabilityStatus::Complete ||
        view_capability.view_count != 2 ||
        session_capability.reference_space_count == 0 ||
        session_capability.reference_space_count > MaximumReferenceSpaceTypes ||
        session_capability.swapchain_format_count == 0 ||
        session_capability.swapchain_format_count > MaximumSwapchainFormats ||
        view_capability.blend_mode_count == 0 ||
        view_capability.blend_mode_count > MaximumEnvironmentBlendModes ||
        system_max_width == 0 || system_max_height == 0) {
        return plan;
    }

    if (!HasReferenceSpace(
            session_capability, XR_REFERENCE_SPACE_TYPE_VIEW)) {
        plan.status = SessionPlanStatus::ViewSpaceUnavailable;
        return plan;
    }
    constexpr std::array<XrReferenceSpaceType, 3> base_space_preference{{
        XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR,
        XR_REFERENCE_SPACE_TYPE_STAGE,
        XR_REFERENCE_SPACE_TYPE_LOCAL}};
    for (const XrReferenceSpaceType candidate : base_space_preference) {
        if (HasReferenceSpace(session_capability, candidate)) {
            plan.base_space = candidate;
            break;
        }
    }
    if (plan.base_space == XR_REFERENCE_SPACE_TYPE_MAX_ENUM) {
        plan.status = SessionPlanStatus::BaseSpaceUnavailable;
        return plan;
    }

    struct PreferredFormat {
        DXGI_FORMAT format;
        bool srgb;
    };
    constexpr std::array<PreferredFormat, 5> color_preference{{
        {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, true},
        {DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, true},
        {DXGI_FORMAT_R8G8B8A8_UNORM, false},
        {DXGI_FORMAT_B8G8R8A8_UNORM, false},
        {DXGI_FORMAT_R16G16B16A16_FLOAT, false},
    }};
    for (const PreferredFormat candidate : color_preference) {
        if (HasFormat(
                session_capability,
                static_cast<std::int64_t>(candidate.format))) {
            plan.color_format = static_cast<std::int64_t>(candidate.format);
            plan.color_format_srgb = candidate.srgb;
            break;
        }
    }
    if (plan.color_format == 0) {
        plan.status = SessionPlanStatus::ColorFormatUnavailable;
        return plan;
    }

    constexpr std::array<XrEnvironmentBlendMode, 3> blend_preference{{
        XR_ENVIRONMENT_BLEND_MODE_OPAQUE,
        XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND,
        XR_ENVIRONMENT_BLEND_MODE_ADDITIVE,
    }};
    for (const XrEnvironmentBlendMode candidate : blend_preference) {
        if (HasEnvironmentBlendMode(view_capability, candidate)) {
            plan.environment_blend_mode = candidate;
            break;
        }
    }
    if (plan.environment_blend_mode == XR_ENVIRONMENT_BLEND_MODE_MAX_ENUM) {
        plan.status =
            SessionPlanStatus::EnvironmentBlendModeUnavailable;
        return plan;
    }

    const XrViewConfigurationView& left = view_capability.views[0];
    const XrViewConfigurationView& right = view_capability.views[1];
    const XrViewConfigurationView* eyes[] = {&left, &right};
    for (const XrViewConfigurationView* eye : eyes) {
        if (eye->type != XR_TYPE_VIEW_CONFIGURATION_VIEW ||
            eye->recommendedImageRectWidth == 0 ||
            eye->recommendedImageRectHeight == 0 ||
            eye->maxImageRectWidth == 0 || eye->maxImageRectHeight == 0 ||
            eye->recommendedImageRectWidth > eye->maxImageRectWidth ||
            eye->recommendedImageRectHeight > eye->maxImageRectHeight) {
            plan.status = SessionPlanStatus::InvalidViewGeometry;
            return plan;
        }
        if (eye->maxSwapchainSampleCount < 1) {
            plan.status = SessionPlanStatus::MultisampleUnsupported;
            return plan;
        }
    }
    plan.eye_width = std::max(
        left.recommendedImageRectWidth, right.recommendedImageRectWidth);
    plan.eye_height = std::max(
        left.recommendedImageRectHeight, right.recommendedImageRectHeight);
    if (plan.eye_width > left.maxImageRectWidth ||
        plan.eye_width > right.maxImageRectWidth ||
        plan.eye_height > left.maxImageRectHeight ||
        plan.eye_height > right.maxImageRectHeight ||
        plan.eye_width > system_max_width || plan.eye_height > system_max_height) {
        plan.status = SessionPlanStatus::NoCommonViewExtent;
        return plan;
    }
    plan.headset_width = plan.eye_width;
    plan.headset_height = plan.eye_height;
    if (drawn_width && drawn_height && drawn_width <= left.maxImageRectWidth && drawn_width <= right.maxImageRectWidth &&
        drawn_height <= left.maxImageRectHeight && drawn_height <= right.maxImageRectHeight &&
        drawn_width <= system_max_width && drawn_height <= system_max_height) {
        plan.eye_width = drawn_width;
        plan.eye_height = drawn_height;
    }

    plan.array_size = 2;
    plan.sample_count = 1;
    plan.status = SessionPlanStatus::Complete;
    return plan;
}

const char* SessionPlanStatusName(SessionPlanStatus status) {
    switch (status) {
    case SessionPlanStatus::Complete:
        return "success";
    case SessionPlanStatus::InvalidCapability:
        return "invalid_capability";
    case SessionPlanStatus::ViewSpaceUnavailable:
        return "view_space_unavailable";
    case SessionPlanStatus::BaseSpaceUnavailable:
        return "base_space_unavailable";
    case SessionPlanStatus::ColorFormatUnavailable:
        return "color_format_unavailable";
    case SessionPlanStatus::EnvironmentBlendModeUnavailable:
        return "environment_blend_mode_unavailable";
    case SessionPlanStatus::InvalidViewGeometry:
        return "invalid_view_geometry";
    case SessionPlanStatus::NoCommonViewExtent:
        return "no_common_view_extent";
    case SessionPlanStatus::MultisampleUnsupported:
        return "multisample_unsupported";
    }
    return "unknown";
}

const char* ReferenceSpaceName(XrReferenceSpaceType space) {
    switch (space) {
    case XR_REFERENCE_SPACE_TYPE_VIEW:
        return "view";
    case XR_REFERENCE_SPACE_TYPE_LOCAL:
        return "local";
    case XR_REFERENCE_SPACE_TYPE_STAGE:
        return "stage";
    case XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR:
        return "local_floor";
    default:
        return "unknown";
    }
}

const char* EnvironmentBlendModeName(XrEnvironmentBlendMode mode) {
    switch (mode) {
    case XR_ENVIRONMENT_BLEND_MODE_OPAQUE:
        return "opaque";
    case XR_ENVIRONMENT_BLEND_MODE_ADDITIVE:
        return "additive";
    case XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND:
        return "alpha_blend";
    default:
        return "unknown";
    }
}

} // namespace xr
