#pragma once

#include <openxr/openxr.h>

#include <array>
#include <cstdint>

namespace xr {

constexpr std::uint32_t MaximumViewConfigurations = 16;
constexpr std::uint32_t MaximumViewsPerConfiguration = 16;
constexpr std::uint32_t MaximumEnvironmentBlendModes = 16;

enum class ViewCapabilityStatus {
    Complete,
    EntrypointMissing,
    ConfigurationEnumerationFailed,
    PrimaryStereoUnavailable,
    PropertiesQueryFailed,
    ViewEnumerationFailed,
    InvalidViewCount,
    BlendModeEnumerationFailed,
    InvalidBlendModeCount,
};

struct ViewCapabilityResult {
    ViewCapabilityStatus status =
        ViewCapabilityStatus::EntrypointMissing;
    XrResult xr_result = XR_ERROR_FUNCTION_UNSUPPORTED;
    std::uint32_t configuration_count = 0;
    XrViewConfigurationProperties properties{
        XR_TYPE_VIEW_CONFIGURATION_PROPERTIES};
    std::uint32_t view_count = 0;
    std::array<XrViewConfigurationView, MaximumViewsPerConfiguration> views{};
    std::uint32_t blend_mode_count = 0;
    std::array<XrEnvironmentBlendMode, MaximumEnvironmentBlendModes> blend_modes{};
};

ViewCapabilityResult QueryPrimaryStereoViewCapability(
    XrInstance instance,
    XrSystemId system_id,
    PFN_xrEnumerateViewConfigurations enumerate_configurations,
    PFN_xrGetViewConfigurationProperties get_properties,
    PFN_xrEnumerateViewConfigurationViews enumerate_views,
    PFN_xrEnumerateEnvironmentBlendModes enumerate_blend_modes);

const char* ViewCapabilityStatusName(ViewCapabilityStatus status);

} // namespace xr
