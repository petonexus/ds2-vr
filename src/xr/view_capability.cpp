#include "xr/view_capability.h"

#include <algorithm>
#include <cstddef>

namespace xr {

ViewCapabilityResult QueryPrimaryStereoViewCapability(
    XrInstance instance,
    XrSystemId system_id,
    PFN_xrEnumerateViewConfigurations enumerate_configurations,
    PFN_xrGetViewConfigurationProperties get_properties,
    PFN_xrEnumerateViewConfigurationViews enumerate_views,
    PFN_xrEnumerateEnvironmentBlendModes enumerate_blend_modes) {
    ViewCapabilityResult result{};
    if (instance == XR_NULL_HANDLE || system_id == XR_NULL_SYSTEM_ID ||
        enumerate_configurations == nullptr || get_properties == nullptr ||
        enumerate_views == nullptr || enumerate_blend_modes == nullptr) {
        return result;
    }

    result.xr_result = enumerate_configurations(
        instance, system_id, 0, &result.configuration_count, nullptr);
    if (XR_FAILED(result.xr_result) || result.configuration_count == 0 ||
        result.configuration_count > MaximumViewConfigurations) {
        result.status = ViewCapabilityStatus::ConfigurationEnumerationFailed;
        return result;
    }
    std::array<XrViewConfigurationType, MaximumViewConfigurations> configurations{};
    std::uint32_t returned_configuration_count = 0;
    result.xr_result = enumerate_configurations(
        instance,
        system_id,
        result.configuration_count,
        &returned_configuration_count,
        configurations.data());
    if (XR_FAILED(result.xr_result) ||
        returned_configuration_count > result.configuration_count) {
        result.status = ViewCapabilityStatus::ConfigurationEnumerationFailed;
        return result;
    }
    result.configuration_count = returned_configuration_count;
    const auto configuration_end =
        configurations.begin() +
        static_cast<std::ptrdiff_t>(result.configuration_count);
    if (std::find(
            configurations.begin(), configuration_end,
            XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO) == configuration_end) {
        result.status = ViewCapabilityStatus::PrimaryStereoUnavailable;
        result.xr_result = XR_ERROR_VIEW_CONFIGURATION_TYPE_UNSUPPORTED;
        return result;
    }

    result.properties = {XR_TYPE_VIEW_CONFIGURATION_PROPERTIES};
    result.xr_result = get_properties(
        instance,
        system_id,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
        &result.properties);
    if (XR_FAILED(result.xr_result)) {
        result.status = ViewCapabilityStatus::PropertiesQueryFailed;
        return result;
    }

    result.xr_result = enumerate_views(
        instance,
        system_id,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
        0,
        &result.view_count,
        nullptr);
    if (XR_FAILED(result.xr_result)) {
        result.status = ViewCapabilityStatus::ViewEnumerationFailed;
        return result;
    }
    if (result.view_count != 2 ||
        result.view_count > MaximumViewsPerConfiguration) {
        result.status = ViewCapabilityStatus::InvalidViewCount;
        result.xr_result = XR_ERROR_VALIDATION_FAILURE;
        return result;
    }
    for (std::uint32_t index = 0; index < result.view_count; ++index) {
        result.views[index] = {XR_TYPE_VIEW_CONFIGURATION_VIEW};
    }
    std::uint32_t returned_view_count = 0;
    result.xr_result = enumerate_views(
        instance,
        system_id,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
        result.view_count,
        &returned_view_count,
        result.views.data());
    if (XR_FAILED(result.xr_result) || returned_view_count != result.view_count) {
        result.status = ViewCapabilityStatus::ViewEnumerationFailed;
        return result;
    }

    result.xr_result = enumerate_blend_modes(
        instance,
        system_id,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
        0,
        &result.blend_mode_count,
        nullptr);
    if (XR_FAILED(result.xr_result)) {
        result.status = ViewCapabilityStatus::BlendModeEnumerationFailed;
        return result;
    }
    if (result.blend_mode_count == 0 ||
        result.blend_mode_count > MaximumEnvironmentBlendModes) {
        result.status = ViewCapabilityStatus::InvalidBlendModeCount;
        result.xr_result = XR_ERROR_VALIDATION_FAILURE;
        return result;
    }
    std::uint32_t returned_blend_mode_count = 0;
    result.xr_result = enumerate_blend_modes(
        instance,
        system_id,
        XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
        result.blend_mode_count,
        &returned_blend_mode_count,
        result.blend_modes.data());
    if (XR_FAILED(result.xr_result) ||
        returned_blend_mode_count != result.blend_mode_count) {
        result.status = ViewCapabilityStatus::BlendModeEnumerationFailed;
        return result;
    }

    result.status = ViewCapabilityStatus::Complete;
    result.xr_result = XR_SUCCESS;
    return result;
}

const char* ViewCapabilityStatusName(ViewCapabilityStatus status) {
    switch (status) {
    case ViewCapabilityStatus::Complete:
        return "success";
    case ViewCapabilityStatus::EntrypointMissing:
        return "entrypoint_missing";
    case ViewCapabilityStatus::ConfigurationEnumerationFailed:
        return "configuration_enumeration_failed";
    case ViewCapabilityStatus::PrimaryStereoUnavailable:
        return "primary_stereo_unavailable";
    case ViewCapabilityStatus::PropertiesQueryFailed:
        return "properties_query_failed";
    case ViewCapabilityStatus::ViewEnumerationFailed:
        return "view_enumeration_failed";
    case ViewCapabilityStatus::InvalidViewCount:
        return "invalid_view_count";
    case ViewCapabilityStatus::BlendModeEnumerationFailed:
        return "blend_mode_enumeration_failed";
    case ViewCapabilityStatus::InvalidBlendModeCount:
        return "invalid_blend_mode_count";
    }
    return "unknown";
}

} // namespace xr
