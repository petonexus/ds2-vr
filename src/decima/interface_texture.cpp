#include "decima/interface_texture.h"

#include <windows.h>

#include "decima/memory.h"

namespace decima {
namespace {

constexpr std::uintptr_t kComposite = 0x25D64F0, kRenderer = 0x623FBC8, kFrame = 0x84A868;
constexpr std::uintptr_t kFlags = 0x30, kHome = 0x64, kSlots = 0x80, kSlot = 0x50;

}  // namespace

std::optional<InterfaceResource> ReadInterface(const void* texture, std::optional<std::uint32_t> frame) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(texture);
    std::uint32_t flags = 0, home = 0;
    if (!ReadMemory(at + kFlags, flags) || !ReadMemory(at + kHome, home)) return {};
    const bool two = (flags & 7) == 2;  // one for even frames and one for odd, as the composite picks them
    if (two && !frame) return {};
    const auto slot = at + kSlots + (two ? *frame & 1 : 0) * kSlot;
    std::uintptr_t resource = 0, other = 0;
    if (!ReadMemory(slot, resource) || !ReadMemory(slot + 8, other) || (other && !ReadMemory(other + 8, resource)) ||
        !resource) return {};
    return InterfaceResource{reinterpret_cast<ID3D12Resource*>(resource), home};
}

bool InterfaceKnown(const void* composite) noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    return base && reinterpret_cast<std::uintptr_t>(composite) == base + kComposite;
}

std::optional<std::uint32_t> RenderFrame(const void* composite) noexcept {
    std::uintptr_t renderer = 0;
    std::uint32_t frame = 0;
    if (!InterfaceKnown(composite) || !ReadMemory(reinterpret_cast<std::uintptr_t>(composite) - kComposite + kRenderer, renderer) ||
        !ReadMemory(renderer + kFrame, frame)) return {};
    return frame;
}

}  // namespace decima
