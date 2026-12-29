#include "xr/view_capability.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>

namespace {

bool g_include_stereo = true;
std::uint32_t g_view_count = 2;
std::uint32_t g_blend_count = 2;
XrResult g_properties_result = XR_SUCCESS;

XrResult XRAPI_PTR FakeEnumerateConfigurations(
    XrInstance,
    XrSystemId,
    std::uint32_t capacity,
    std::uint32_t* count,
    XrViewConfigurationType* configurations) {
    *count = g_include_stereo ? 2u : 1u;
    if (capacity == 0) {
        return XR_SUCCESS;
    }
    configurations[0] = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_MONO;
    if (g_include_stereo) {
        configurations[1] = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    }
    return XR_SUCCESS;
}

XrResult XRAPI_PTR FakeGetProperties(
    XrInstance,
    XrSystemId,
    XrViewConfigurationType type,
    XrViewConfigurationProperties* properties) {
    if (type != XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO ||
        properties == nullptr ||
        properties->type != XR_TYPE_VIEW_CONFIGURATION_PROPERTIES) {
        return XR_ERROR_VALIDATION_FAILURE;
    }
    properties->fovMutable = XR_FALSE;
    return g_properties_result;
}

XrResult XRAPI_PTR FakeEnumerateViews(
    XrInstance,
    XrSystemId,
    XrViewConfigurationType type,
    std::uint32_t capacity,
    std::uint32_t* count,
    XrViewConfigurationView* views) {
    if (type != XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO) {
        return XR_ERROR_VALIDATION_FAILURE;
    }
    *count = g_view_count;
    if (capacity == 0) {
        return XR_SUCCESS;
    }
    for (std::uint32_t index = 0; index < g_view_count; ++index) {
        if (views[index].type != XR_TYPE_VIEW_CONFIGURATION_VIEW) {
            return XR_ERROR_VALIDATION_FAILURE;
        }
        views[index].recommendedImageRectWidth = 2016 + index;
        views[index].maxImageRectWidth = 4096;
        views[index].recommendedImageRectHeight = 2240 + index;
        views[index].maxImageRectHeight = 4096;
        views[index].recommendedSwapchainSampleCount = 1;
        views[index].maxSwapchainSampleCount = 4;
    }
    return XR_SUCCESS;
}

XrResult XRAPI_PTR FakeEnumerateBlendModes(
    XrInstance,
    XrSystemId,
    XrViewConfigurationType type,
    std::uint32_t capacity,
    std::uint32_t* count,
    XrEnvironmentBlendMode* modes) {
    if (type != XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO) {
        return XR_ERROR_VALIDATION_FAILURE;
    }
    *count = g_blend_count;
    if (capacity == 0) {
        return XR_SUCCESS;
    }
    modes[0] = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    if (g_blend_count > 1) {
        modes[1] = XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
    }
    return XR_SUCCESS;
}

void Reset() {
    g_include_stereo = true;
    g_view_count = 2;
    g_blend_count = 2;
    g_properties_result = XR_SUCCESS;
}

xr::ViewCapabilityResult Query() {
    return xr::QueryPrimaryStereoViewCapability(
        reinterpret_cast<XrInstance>(std::uintptr_t{1}),
        static_cast<XrSystemId>(1),
        &FakeEnumerateConfigurations,
        &FakeGetProperties,
        &FakeEnumerateViews,
        &FakeEnumerateBlendModes);
}

void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        std::exit(1);
    }
}

} // namespace

int main() {
    using namespace xr;
    Reset();
    const auto complete = Query();
    Require(complete.status == ViewCapabilityStatus::Complete &&
                complete.configuration_count == 2 && complete.view_count == 2 &&
                complete.views[0].recommendedImageRectWidth == 2016 &&
                complete.views[1].recommendedImageRectHeight == 2241 &&
                complete.blend_mode_count == 2 &&
                complete.blend_modes[0] == XR_ENVIRONMENT_BLEND_MODE_OPAQUE,
            "primary stereo geometry and blend modes are returned exactly");

    Reset();
    g_include_stereo = false;
    Require(Query().status ==
                ViewCapabilityStatus::PrimaryStereoUnavailable,
            "missing primary stereo fails closed");

    Reset();
    g_properties_result = XR_ERROR_RUNTIME_FAILURE;
    Require(Query().status ==
                ViewCapabilityStatus::PropertiesQueryFailed,
            "view-properties failure is preserved");

    Reset();
    g_view_count = 1;
    Require(Query().status == ViewCapabilityStatus::InvalidViewCount,
            "non-stereo view count is rejected");

    Reset();
    g_blend_count = 0;
    Require(Query().status == ViewCapabilityStatus::InvalidBlendModeCount,
            "empty environment blend-mode set is rejected");

    const auto missing = QueryPrimaryStereoViewCapability(
        reinterpret_cast<XrInstance>(std::uintptr_t{1}), static_cast<XrSystemId>(1),
        nullptr, &FakeGetProperties, &FakeEnumerateViews,
        &FakeEnumerateBlendModes);
    Require(missing.status == ViewCapabilityStatus::EntrypointMissing,
            "missing entrypoint causes no query");

    std::cout << "[PASS] OpenXR primary-stereo view capability is bounded and session-free.\n";
    return 0;
}
