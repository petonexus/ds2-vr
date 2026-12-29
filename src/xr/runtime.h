// The connection to the headset software: one OpenXR instance and the headset it found.
#pragma once

#include <memory>
#include <string>

#include "xr/openxr_d3d12.h"
#include "xr/view_capability.h"

namespace xr {

// "xrCreateSession failed: XR_ERROR_..." for logs and messages.
std::string Describe(const char* call, XrResult result);

// Select the runtime before other OpenXR calls. Only the private OFXR mode asks for an explicit layer.
bool UseRuntime(const std::string& manifest_utf8, std::string& error);

class Runtime {
public:
    // Null, with the reason in `error`, when there is no runtime, no headset or no Direct3D 12 support.
    static std::unique_ptr<Runtime> Open(const char* application, std::string& error, const char* expected_runtime = nullptr,
                                         bool request_clock = false, bool allow_bridge = true);
    ~Runtime();
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    PFN_xrConvertWin32PerformanceCounterToTimeKHR clock() const { return clock_; }
    XrInstance instance() const { return instance_; }
    XrSystemId system() const { return system_; }
    const XrSystemProperties& properties() const { return properties_; }
    const ViewCapabilityResult& views() const { return views_; }
    // The graphics card the headset is connected to. All zero when the runtime does not name one.
    LUID adapter() const { return requirements_.adapterLuid; }
    D3D_FEATURE_LEVEL feature_level() const { return requirements_.minFeatureLevel; }

private:
    Runtime() = default;

    PFN_xrConvertWin32PerformanceCounterToTimeKHR clock_ = nullptr;
    XrInstance instance_ = XR_NULL_HANDLE;
    XrSystemId system_ = XR_NULL_SYSTEM_ID;
    XrSystemProperties properties_{XR_TYPE_SYSTEM_PROPERTIES};
    XrGraphicsRequirementsD3D12KHR requirements_{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D12_KHR};
    ViewCapabilityResult views_;
};

}  // namespace xr
