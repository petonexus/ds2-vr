#pragma once

#include "xr/view_capability.h"

#include <array>
#include <cstdint>

namespace xr {

constexpr std::uint32_t MaximumReferenceSpaceTypes = 32;
constexpr std::uint32_t MaximumSwapchainFormats = 64;

// What the runtime offers an open session.
struct SessionCapability {
    std::uint32_t reference_space_count = 0;
    std::array<XrReferenceSpaceType, MaximumReferenceSpaceTypes>
        reference_spaces{};
    std::uint32_t swapchain_format_count = 0;
    std::array<std::int64_t, MaximumSwapchainFormats> swapchain_formats{};
};

enum class SessionPlanStatus {
    Complete,
    InvalidCapability,
    ViewSpaceUnavailable,
    BaseSpaceUnavailable,
    ColorFormatUnavailable,
    EnvironmentBlendModeUnavailable,
    InvalidViewGeometry,
    NoCommonViewExtent,
    MultisampleUnsupported,
};

struct SessionPlan {
    SessionPlanStatus status =
        SessionPlanStatus::InvalidCapability;
    XrReferenceSpaceType base_space = XR_REFERENCE_SPACE_TYPE_MAX_ENUM;
    std::int64_t color_format = 0;
    bool color_format_srgb = false;
    XrEnvironmentBlendMode environment_blend_mode =
        XR_ENVIRONMENT_BLEND_MODE_MAX_ENUM;
    std::uint32_t eye_width = 0;
    std::uint32_t eye_height = 0;
    std::uint32_t border_x = 0;  // pixels that the images have past the eye's picture on each side, see WithBorder
    std::uint32_t border_y = 0;
    std::uint32_t image_width = 0;  // of the images, when they hold more pixels than the picture and its border
    std::uint32_t image_height = 0;
    std::uint32_t headset_width = 0;  // what the headset recommends, whatever size the eyes take
    std::uint32_t headset_height = 0;
    std::uint32_t array_size = 0;
    std::uint32_t sample_count = 0;
};

// How large one slice of the images is, with the border.
inline std::uint32_t ImageWidth(const SessionPlan& plan) { return plan.image_width ? plan.image_width : plan.eye_width + 2 * plan.border_x; }
inline std::uint32_t ImageHeight(const SessionPlan& plan) { return plan.image_height ? plan.image_height : plan.eye_height + 2 * plan.border_y; }

// `drawn_width` and `drawn_height`, when not zero, are the size the game draws each eye at. The eyes then take that size
// rather than the headset's recommended one, as long as the headset can take it.
SessionPlan BuildSessionPlan(
    const ViewCapabilityResult& view_capability,
    const SessionCapability& session_capability,
    std::uint32_t system_max_width,
    std::uint32_t system_max_height,
    std::uint32_t drawn_width = 0,
    std::uint32_t drawn_height = 0);

const char* SessionPlanStatusName(SessionPlanStatus status);
const char* ReferenceSpaceName(XrReferenceSpaceType space);
const char* EnvironmentBlendModeName(XrEnvironmentBlendMode mode);

} // namespace xr
