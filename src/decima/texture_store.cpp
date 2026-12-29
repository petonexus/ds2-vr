#include "decima/texture_store.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>

#include "decima/memory.h"

namespace decima::store {
namespace {

constexpr std::size_t kBudgets = 0xEA488;                                // of the device
constexpr std::size_t kKept = 0x84A5B0;                                  // of the device: bytes that the store of the textures takes
constexpr std::size_t kCapped = 0x8D8, kMeshes = 0x8E0, kTextures = 0x8E8;  // of the budgets: whether the caps count, and both, in bytes
constexpr std::array kTextureCaps{2000 * kMegabyte, 2400 * kMegabyte, 3400 * kMegabyte, kVeryHigh};
constexpr std::array kMeshCaps{2300 * kMegabyte, 3000 * kMegabyte, 3500 * kMegabyte};

// Only over the number that was read: when the player changes the quality in that very moment, the game's new cap stays.
bool Replace(std::uintptr_t at, std::uint64_t was, std::uint64_t value) noexcept {
    __try {
        const auto old = InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(at), static_cast<LONG64>(value), static_cast<LONG64>(was));
        return static_cast<std::uint64_t>(old) == was;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

std::uintptr_t DeviceNow(std::uintptr_t device) noexcept {
    std::uintptr_t now = 0;
    return device && ReadMemory(device, now) ? now : 0;
}

bool IsGames(std::uint64_t textures) { return std::ranges::find(kTextureCaps, textures) != kTextureCaps.end(); }

}  // namespace

std::optional<std::uintptr_t> DeviceOf(const void* caps_set) noexcept {
    if (!caps_set) return std::nullopt;
    std::int32_t displacement;
    std::memcpy(&displacement, static_cast<const std::byte*>(caps_set) + 3, sizeof displacement);
    return reinterpret_cast<std::uintptr_t>(caps_set) + 7 + displacement;
}

std::optional<Store> Read(std::uintptr_t device, std::uint64_t ours) noexcept {
    const auto now = DeviceNow(device), at = now + kBudgets;
    std::uint8_t capped = 0;
    std::uint64_t meshes = 0;
    Store store{};
    if (!now || !ReadMemory(at + kCapped, capped) || !ReadMemory(at + kMeshes, meshes) || !ReadMemory(at + kTextures, store.most) ||
        !ReadMemory(now + kKept, store.kept) || capped != 1 || std::ranges::find(kMeshCaps, meshes) == kMeshCaps.end() ||
        (store.most != ours && !IsGames(store.most))) return std::nullopt;
    return store;
}

std::optional<std::uint64_t> Hold(std::uintptr_t device, std::uint64_t ours, bool lower) noexcept {
    const auto now = Read(device, ours);
    if (!now) return std::nullopt;
    const auto wanted = lower ? ours : kVeryHigh;
    if (now->most == wanted || IsGames(ours) || (now->most != ours && now->most != kVeryHigh)) return now->most;
    return Replace(DeviceNow(device) + kBudgets + kTextures, now->most, wanted) ? std::optional(wanted) : std::nullopt;
}

}  // namespace decima::store
