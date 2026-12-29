#include "xr/frame_generation.h"

#include <windows.h>
#include <tlhelp32.h>

#include <iterator>
#include <string>

#include "core/json.h"

namespace xr {
namespace {

// OFXR_DlssGuideStatisticsV2 of its include/xrfg/provider_api.hpp, v0.5.1. Its size is checked by the layer.
struct GuideStatistics {
    std::uint32_t size = sizeof(GuideStatistics), version = 2;
    std::uint64_t published = 0, with_depth = 0, refused = 0, copies = 0, failed_copies = 0, asked = 0, missing_eye = 0,
                  stale = 0, other_queue = 0, matched = 0, not_consecutive = 0, invalid = 0, used = 0, last_used = 0;
    std::uint32_t status = 0;
    std::uint64_t fsr[3]{};
    std::uint32_t fsr_status = 0;
};
static_assert(sizeof(GuideStatistics) == 160);

char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// Whether the lower-case `needle` is somewhere in `name`, in any case.
bool Contains(std::string_view name, std::string_view needle) {
    if (name.size() < needle.size()) return false;
    for (std::size_t at = 0; at + needle.size() <= name.size(); ++at) {
        bool match = true;
        for (std::size_t i = 0; i < needle.size(); ++i) {
            if (Lower(name[at + i]) != needle[i]) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

}  // namespace

// OFXR-Bridge ships its layer as XR_APILAYER_XRFrameBridge_diagnostic.dll, in a folder named ofxr.
bool IsFrameGenerationLayer(std::string_view name) {
    name.remove_prefix(name.find_last_of("/\\") + 1);
    if (Contains(name, "foveated") || Contains(name, "vulkan_queue") || Contains(name, "amd_fidelityfx")) return false;
    return Contains(name, "ofxr") || Contains(name, "xrframebridge");
}

bool IsFrameGenerationLayerLoaded() {
    // The snapshot fails with ERROR_BAD_LENGTH while another thread loads or unloads a module: try again a few times.
    HANDLE snapshot = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 5 && snapshot == INVALID_HANDLE_VALUE; ++attempt) {
        snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, GetCurrentProcessId());
        if (snapshot == INVALID_HANDLE_VALUE && GetLastError() != ERROR_BAD_LENGTH) break;
    }
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    bool found = false;
    if (Module32FirstW(snapshot, &entry)) {
        do {
            std::string name;  // the file's own name: a folder of the mod's may well be called ofxr
            for (const wchar_t* p = entry.szModule; *p; ++p) name.push_back(*p < 128 ? static_cast<char>(*p) : '?');
            if (IsFrameGenerationLayer(name)) {
                found = true;
                break;
            }
        } while (Module32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return found;
}

std::span<const char* const> ExplicitLayers(bool bridge, bool foveation) {
    static constexpr const char* kLayers[]{"XR_APILAYER_OFXR_foveated", "XR_APILAYER_OFXRBridge"};
    if (!bridge) return {};
    return foveation ? std::span(kLayers) : std::span(kLayers).subspan(1);
}

std::string GuideReport(ReadGuides read) {
    static constexpr const char* kStatus[]{"disabled", "waiting_for_dlss", "output_not_direct", "queue_mismatch", "invalid_input",
                                           "temporal_mismatch", "used", "waiting_for_depth", "native_unavailable",
                                           "multi_frame_unsupported", "native_evaluate_failed", "native_resizing", "half_rate_guides"};
    GuideStatistics seen;
    if (!read || !read(&seen)) return "null";
    return core::Json().Add("status", seen.status < std::size(kStatus) ? kStatus[seen.status] : "unknown")
        .Add("used", seen.used).Add("published", seen.published).Add("with_depth", seen.with_depth).Add("asked", seen.asked)
        .Add("matched", seen.matched).Add("not_consecutive", seen.not_consecutive).Add("missing_eye", seen.missing_eye)
        .Add("stale", seen.stale).Add("refused", seen.refused).Add("invalid", seen.invalid)
        .Add("other_queue", seen.other_queue).Add("failed_copies", seen.failed_copies).Text();
}

std::string GuideReport() {
    const auto layer = GetModuleHandleW(L"XR_APILAYER_XRFrameBridge_diagnostic.dll");
    return GuideReport(layer ? reinterpret_cast<ReadGuides>(GetProcAddress(layer, "OFXR_GetDlssGuideStatisticsV2")) : nullptr);
}

bool SubmitFrame(bool again, bool flat, bool frame_generation) { return !(again && !flat && frame_generation); }

}  // namespace xr
