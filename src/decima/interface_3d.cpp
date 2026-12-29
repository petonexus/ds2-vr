#include "decima/interface_3d.h"

#include <algorithm>
#include <array>
#include <cstring>

#include "decima/memory.h"

namespace decima {
namespace {

// Of the component: its resource, and the block of its own, which holds a scale.
constexpr std::uintptr_t kResource = 0x30, kOwnBlock = 0x58, kOwnScale = 0x1C;
// Of the resource.
constexpr std::uintptr_t kTargetWidth = 0x20, kTargetHeight = 0x24;
// Of the object that the global points to.
constexpr std::uintptr_t kDefaultScale = 0x50;

// In the function, from its start: mov rax, [rip + disp32]; vmovss xmm2, [rax + 0x50]. That load is the default scale.
constexpr std::uintptr_t kLoad = 0x1B;
constexpr std::array<std::uint8_t, 3> kLoadGlobal{0x48, 0x8B, 0x05};
constexpr std::array<std::uint8_t, 5> kLoadScale{0xC5, 0xFA, 0x10, 0x50, 0x50};

// The game cuts the product to an int and keeps it in 16 bits, but never under 1. A product that does not fit an int, or that
// is not a number, gives the conversion's own answer, which is under 1 as well.
std::uint16_t CreatedSize(std::uint32_t target, float scale) noexcept {
    const float product = static_cast<float>(target) * scale;
    if (!(product >= 2.0f && product < 2147483648.0f)) return 1;
    return static_cast<std::uint16_t>(static_cast<std::int32_t>(product));
}

}  // namespace

std::uintptr_t DefaultScaleSlotAt(const void* function) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(function) + kLoad;
    std::array<std::uint8_t, 12> code{};
    if (!ReadMemory(at, code) || !std::equal(kLoadGlobal.begin(), kLoadGlobal.end(), code.begin()) ||
        !std::equal(kLoadScale.begin(), kLoadScale.end(), code.begin() + 7)) return 0;
    std::int32_t displacement;
    std::memcpy(&displacement, code.data() + 3, sizeof displacement);
    return at + 7 + static_cast<std::uintptr_t>(static_cast<std::intptr_t>(displacement));
}

std::optional<float> ReadDefaultScale(std::uintptr_t slot) noexcept {
    std::uintptr_t object = 0;
    float scale = 0;
    if (!ReadMemory(slot, object) || !ReadMemory(object + kDefaultScale, scale)) return {};
    return scale;
}

std::optional<InterfaceTarget> ReadInterfaceTarget(const void* component, std::uintptr_t default_slot) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(component);
    std::uintptr_t resource = 0, block = 0;
    InterfaceTarget target;
    if (!ReadMemory(at + kResource, resource) || !ReadMemory(at + kOwnBlock, block) ||
        !ReadMemory(resource + kTargetWidth, target.width) || !ReadMemory(resource + kTargetHeight, target.height)) return {};
    target.own_scale = block != 0;
    if (target.own_scale) {
        if (!ReadMemory(block + kOwnScale, target.scale)) return {};
    } else if (const auto scale = ReadDefaultScale(default_slot)) {
        target.scale = *scale;
    } else {
        return {};
    }
    target.created_width = CreatedSize(target.width, target.scale);
    target.created_height = CreatedSize(target.height, target.scale);
    return target;
}

}  // namespace decima
