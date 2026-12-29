#include "decima/present_gate.h"

#include <windows.h>

#include <cstring>

#include "decima/eye_records.h"
#include "decima/memory.h"

namespace decima {
namespace {

constexpr std::size_t kHide = 0x90C, kHideFrame = 0x908, kViewRequests = 0x8F8, kFrame = 0x84A868;  // the signature holds three
constexpr std::uint32_t kMostHidden = 2;
constexpr std::int32_t kMostViews = 64, kMostCameras = 64;
constexpr std::size_t kCameraRow = 0x90;

// What a RIP-relative operand names: its four bytes are at `operand` and the instruction ends at `end`.
std::uintptr_t Named(std::uintptr_t site, std::size_t operand, std::size_t end) noexcept {
    std::int32_t offset = 0;
    return site && ReadMemory(site + operand, offset) ? site + end + static_cast<std::intptr_t>(offset) : 0;
}

}  // namespace

PresentGate::PresentGate(const void* decision) noexcept {
    const auto site = reinterpret_cast<std::uintptr_t>(decision);
    const auto allowed = Named(site, 3, 7), renderer = Named(site, 10, 14), device = Named(site, 28, 32);
    if (!allowed || !renderer || !device) return;
    allowed_ = allowed;
    renderer_ = renderer;
    device_ = device;
}

std::optional<PresentState> PresentGate::Read(const void* renderer) const noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(renderer);
    std::uintptr_t current = 0, device = 0;
    std::uint32_t frame = 0;
    std::uint8_t allowed = 0;
    PresentState out;
    if (!renderer_ || !base || !ReadMemory(renderer_, current) || current != base || !ReadMemory(device_, device) || !device ||
        !ReadMemory(device + kFrame, out.frame) || !ReadMemory(base + kHide, out.hide) || !ReadMemory(base + kHideFrame, frame) ||
        !ReadMemory(base + kViewRequests, out.views) || !ReadMemory(allowed_, allowed)) return {};
    out.this_frame = frame == out.frame;
    out.allowed = allowed != 0;
    return out;
}

bool PresentGate::Show(void* renderer, const PresentState& seen) const noexcept {
    if (!seen.Hidden() || seen.hide > kMostHidden) return false;
    const auto now = Read(renderer);
    if (!now || now->hide != seen.hide || now->frame != seen.frame || !now->this_frame) return false;
    auto* const count = reinterpret_cast<volatile long*>(static_cast<std::byte*>(renderer) + kHide);
    return InterlockedCompareExchange(count, 0, static_cast<long>(seen.hide)) == static_cast<long>(seen.hide);
}

bool DropCut(std::byte* record) noexcept {
    std::uint16_t requests = 0;
    std::memcpy(&requests, record + kRecordRequests, sizeof requests);
    if (!(requests & kCutRequests)) return false;
    requests &= static_cast<std::uint16_t>(~kCutRequests);
    std::memcpy(record + kRecordRequests, &requests, sizeof requests);
    return true;
}

std::uint16_t CutRequested(const void* source) noexcept {
    EyeSourceSet set{};
    std::uint16_t requests = 0;
    if (!ReadMemory(reinterpret_cast<std::uintptr_t>(source), set) || set.count < 1 || !set.records ||
        !ReadMemory(reinterpret_cast<std::uintptr_t>(set.records) + kRecordRequests, requests)) return 0;
    return requests & kCutRequests;
}

std::optional<CutView> ReadCutView(const void* cut_every_view) noexcept {
    const auto slot = Named(reinterpret_cast<std::uintptr_t>(cut_every_view), 3, 7);
    std::uintptr_t manager = 0, views = 0;
    std::int32_t count = 0;
    if (!slot || !ReadMemory(slot, manager) || !manager || !ReadMemory(manager + 0xA2A0, count) || count < 1 ||
        count > kMostViews || !ReadMemory(manager + 0xA2A8, views) || !views) return {};
    for (std::int32_t i = 0; i < count; ++i) {
        std::uintptr_t view = 0, rows = 0, camera = 0, table = 0;
        std::uint8_t enabled = 0;
        CutView out;
        if (!ReadMemory(views + static_cast<std::size_t>(i) * sizeof view, view) || !view ||
            !ReadMemory(view + 0x7C0, enabled) || !enabled) continue;
        if (!ReadMemory(view + 0x764, out.request) || !ReadMemory(view + 0x768, out.cameras) ||
            !ReadMemory(view + 0x798, out.held) || !ReadMemory(view + 0x79C, out.until)) return {};
        if (out.cameras > 0 && out.cameras <= kMostCameras && ReadMemory(view + 0x770, rows) && rows &&
            ReadMemory(rows + static_cast<std::size_t>(out.cameras - 1) * kCameraRow, camera) && camera && ReadMemory(camera, table)) {
            out.last = camera;
            const auto image = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
            out.camera = table > image ? table - image : 0;
        }
        return out;
    }
    return {};
}

}  // namespace decima
