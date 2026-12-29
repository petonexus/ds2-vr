#include "xr/runtime.h"

#include <openxr/openxr_reflection.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "xr/frame_generation.h"

namespace xr {
namespace {

const char* Name(XrResult result) {
    switch (result) {
#define XR_RESULT_NAME(name, value) \
    case name:                      \
        return #name;
        XR_LIST_ENUM_XrResult(XR_RESULT_NAME)
#undef XR_RESULT_NAME
    }
    return "unknown result";
}

bool SupportsD3D12(std::string& error, bool& clock) {
    std::uint32_t count = 0;
    XrResult result = xrEnumerateInstanceExtensionProperties(nullptr, 0, &count, nullptr);
    std::vector<XrExtensionProperties> extensions(count, {XR_TYPE_EXTENSION_PROPERTIES});
    if (XR_SUCCEEDED(result)) {
        result = xrEnumerateInstanceExtensionProperties(nullptr, count, &count, extensions.data());
    }
    if (XR_FAILED(result)) {
        error = Describe("xrEnumerateInstanceExtensionProperties", result);
        return false;
    }
    clock = clock && std::any_of(extensions.begin(), extensions.end(), [](const XrExtensionProperties& e) {
        return std::strcmp(e.extensionName, XR_KHR_WIN32_CONVERT_PERFORMANCE_COUNTER_TIME_EXTENSION_NAME) == 0;
    });
    if (std::none_of(extensions.begin(), extensions.end(), [](const XrExtensionProperties& extension) {
            return std::strcmp(extension.extensionName, XR_KHR_D3D12_ENABLE_EXTENSION_NAME) == 0;
        })) {
        error = "the OpenXR runtime does not support Direct3D 12";
        return false;
    }
    return true;
}

}  // namespace

std::string Describe(const char* call, XrResult result) { return std::string(call) + " failed: " + Name(result); }

bool UseRuntime(const std::string& manifest_utf8, std::string& error) {
    PFN_xrVoidFunction address = nullptr;
    if (xrGetInstanceProcAddr(XR_NULL_HANDLE, "xrInitializeLoaderKHR", &address) != XR_SUCCESS || !address) {
        error = "this OpenXR loader cannot be given a runtime";
        return false;
    }
    const XrLoaderInitPropertyValueEXT values[]{{"XR_RUNTIME_JSON", manifest_utf8.c_str()}, {"XR_ENABLE_API_LAYERS", ""}};
    XrLoaderInitInfoPropertiesEXT info{XR_TYPE_LOADER_INIT_INFO_PROPERTIES_EXT};
    info.propertyValueCount = static_cast<std::uint32_t>(std::size(values));
    info.propertyValues = values;
    const auto initialize = reinterpret_cast<PFN_xrInitializeLoaderKHR>(address);
    const auto result = initialize(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&info));
    if (XR_FAILED(result)) error = Describe("xrInitializeLoaderKHR", result);
    return XR_SUCCEEDED(result);
}

std::unique_ptr<Runtime> Runtime::Open(const char* application, std::string& error, const char* expected_runtime,
                                       bool request_clock, bool allow_bridge) {
    if (!SupportsD3D12(error, request_clock)) return nullptr;
    std::unique_ptr<Runtime> runtime(new Runtime);
    const auto failed = [&](const char* call, XrResult result) {
        if (XR_SUCCEEDED(result)) return false;
        error = Describe(call, result);
        return true;
    };

    const char* extensions[]{XR_KHR_D3D12_ENABLE_EXTENSION_NAME, XR_KHR_WIN32_CONVERT_PERFORMANCE_COUNTER_TIME_EXTENSION_NAME};
    XrInstanceCreateInfo create{XR_TYPE_INSTANCE_CREATE_INFO};
    // A fixed OFXR session names its layers. A missing one must fail at instance creation.
    const auto asked = [](const wchar_t* name) {
        wchar_t flag[2]{};
        return GetEnvironmentVariableW(name, flag, 2) == 1 && flag[0] == L'1';
    };
    const auto layers = ExplicitLayers(allow_bridge && asked(L"DS2VR_EXPLICIT_OFXR"), asked(L"DS2VR_EXPLICIT_FOVEA"));
    create.enabledApiLayerCount = static_cast<std::uint32_t>(layers.size());
    create.enabledApiLayerNames = layers.data();
    strncpy_s(create.applicationInfo.applicationName, application, _TRUNCATE);
    create.applicationInfo.apiVersion = XR_API_VERSION_1_0;
    create.enabledExtensionCount = request_clock && !expected_runtime ? 2 : 1;
    create.enabledExtensionNames = extensions;
    auto made = xrCreateInstance(&create, &runtime->instance_);
    if (made == XR_ERROR_EXTENSION_NOT_PRESENT && create.enabledExtensionCount == 2) {
        create.enabledExtensionCount = 1;
        made = xrCreateInstance(&create, &runtime->instance_);
    }
    if (failed("xrCreateInstance", made)) return nullptr;
    if (create.enabledExtensionCount == 2) {
        PFN_xrVoidFunction convert = nullptr;
        if (xrGetInstanceProcAddr(runtime->instance_, "xrConvertWin32PerformanceCounterToTimeKHR", &convert) == XR_SUCCESS) {
            runtime->clock_ = reinterpret_cast<PFN_xrConvertWin32PerformanceCounterToTimeKHR>(convert);
        }
    }

    if (expected_runtime) {
        XrInstanceProperties instance{XR_TYPE_INSTANCE_PROPERTIES};
        if (failed("xrGetInstanceProperties", xrGetInstanceProperties(runtime->instance_, &instance))) return nullptr;
        if (std::strcmp(instance.runtimeName, expected_runtime) != 0) {
            error = "the OpenXR loader did not select the approved runtime";
            return nullptr;
        }
    }

    XrSystemGetInfo get{XR_TYPE_SYSTEM_GET_INFO};
    get.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    if (failed("xrGetSystem", xrGetSystem(runtime->instance_, &get, &runtime->system_))) return nullptr;
    if (failed("xrGetSystemProperties",
               xrGetSystemProperties(runtime->instance_, runtime->system_, &runtime->properties_))) {
        return nullptr;
    }

    runtime->views_ = QueryPrimaryStereoViewCapability(
        runtime->instance_, runtime->system_, xrEnumerateViewConfigurations, xrGetViewConfigurationProperties,
        xrEnumerateViewConfigurationViews, xrEnumerateEnvironmentBlendModes);
    if (runtime->views_.status != ViewCapabilityStatus::Complete) {
        error = std::string("the headset's two views cannot be used: ") +
                ViewCapabilityStatusName(runtime->views_.status);
        return nullptr;
    }

    PFN_xrGetD3D12GraphicsRequirementsKHR get_requirements = nullptr;
    if (failed("xrGetInstanceProcAddr",
               xrGetInstanceProcAddr(runtime->instance_, "xrGetD3D12GraphicsRequirementsKHR",
                                     reinterpret_cast<PFN_xrVoidFunction*>(&get_requirements))) ||
        failed("xrGetD3D12GraphicsRequirementsKHR",
               get_requirements(runtime->instance_, runtime->system_, &runtime->requirements_))) {
        return nullptr;
    }
    return runtime;
}

Runtime::~Runtime() {
    if (instance_ != XR_NULL_HANDLE) xrDestroyInstance(instance_);
}

}  // namespace xr
