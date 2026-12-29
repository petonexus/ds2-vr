#include "decima/lens_drops.h"

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstring>

#include "decima/memory.h"

namespace decima::lens_drops {
namespace {

constexpr std::uintptr_t kTable = 0x3410350, kRecord = 0x5D7E580;
constexpr unsigned kSize = 0xA0;
constexpr std::size_t kId = 0x10, kSystemCount = 0x30, kSystems = 0x38, kCameraBound = 0x86;  // of a ParticleEffectResource
constexpr std::uintptr_t kObjectSpace = 0x1B4;                                    // of each ParticleSystemResource
constexpr std::uint32_t kMostSystems = 64;

template <typename T>
T At(const std::array<std::byte, kSize>& bytes, std::size_t at) noexcept {
    T value;
    std::memcpy(&value, bytes.data() + at, sizeof value);
    return value;
}

}  // namespace

std::uintptr_t ResourceTable() noexcept {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    return base && IsPrimaryTable(base + kTable, base + kRecord, kSize) ? base + kTable : 0;
}

std::optional<std::array<std::uint8_t, 16>> NameOf(const void* resource, std::uintptr_t table) noexcept {
    std::array<std::byte, kSize> bytes;
    if (!table || !resource || !ReadMemory(reinterpret_cast<std::uintptr_t>(resource), bytes) || At<std::uintptr_t>(bytes, 0) != table) return {};
    return At<std::array<std::uint8_t, 16>>(bytes, kId);
}

bool Is(const void* resource, std::uintptr_t table) noexcept {
    std::array<std::byte, kSize> bytes;
    if (!table || !resource || static_cast<const std::uint8_t*>(resource)[kCameraBound] == 0 ||
        !ReadMemory(reinterpret_cast<std::uintptr_t>(resource), bytes) || At<std::uintptr_t>(bytes, 0) != table ||
        At<std::array<std::uint8_t, 16>>(bytes, kId) != kDrops) return false;
    const auto systems = At<std::uint32_t>(bytes, kSystemCount);
    const auto list = At<std::uintptr_t>(bytes, kSystems);
    if (systems > kMostSystems) return false;
    std::uint32_t carried = 0;
    for (std::uint32_t i = 0; i < systems; ++i) {
        std::uintptr_t system = 0;
        std::uint8_t own = 0;
        if (!ReadMemory(list + i * sizeof system, system) || !ReadMemory(system + kObjectSpace, own)) return false;
        carried += own != 0;
    }
    return carried * 2 > systems;
}

}  // namespace decima::lens_drops
