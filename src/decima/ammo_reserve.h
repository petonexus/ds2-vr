// The native inventory stores a count per ammunition tag. The active weapon's counters are refreshed from it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "decima/memory.h"

namespace decima {

struct AmmoReserve {
    std::uintptr_t table;
    std::int32_t mode, count, index;
    std::uint8_t tag;
    std::uint32_t amount;
    bool operator==(const AmmoReserve&) const = default;
    std::uintptr_t field() const { return table + 8 * static_cast<std::size_t>(index) + 4; }
};

// Never follow the game's -1 fallback. Missing, duplicate and changing tags give no usable slot.
inline std::optional<AmmoReserve> ReadAmmoReserve(std::uintptr_t behavior) noexcept {
    constexpr std::size_t kMode = 0x2F0, kFirst = 0x68, kStride = 0x28, kTag = 2, kReserveCount = 0x200;
    struct Reserve {
        std::uint8_t tag;
        std::byte padding[3];
        std::uint32_t amount;
    };
    static_assert(sizeof(Reserve) == 8 && offsetof(Reserve, amount) == 4);
    std::array<Reserve, kReserveCount / sizeof(Reserve)> entries{};
    std::uintptr_t table = 0, current = 0;
    std::int32_t mode = 0, count = 0, verified = 0;
    std::uint8_t tag = 0, check = 0;
    if (!behavior || behavior > UINTPTR_MAX - 0x308 || !ReadMemory(behavior + kMode, mode) || mode < 0 ||
        static_cast<std::size_t>(mode) >= (kMode - kFirst) / kStride) return {};
    const auto tag_at = behavior + kFirst + kStride * mode + kTag;
    if (!ReadMemory(tag_at, tag) || !ReadMemory(behavior + 0x300, table) || !table || table > UINTPTR_MAX - kReserveCount ||
        !ReadMemory(table + kReserveCount, count) || count <= 0 || count > static_cast<int>(entries.size()) ||
        !ReadMemory(table, entries.data(), sizeof(Reserve) * static_cast<std::size_t>(count))) return {};
    std::optional<AmmoReserve> reserve;
    for (int i = 0; i < count; ++i) {
        if (entries[i].tag != tag) continue;
        if (reserve || entries[i].amount > INT32_MAX) return {};
        reserve = AmmoReserve{table, mode, count, i, tag, entries[i].amount};
    }
    if (!reserve || !ReadMemory(behavior + kMode, verified) || verified != mode ||
        !ReadMemory(behavior + 0x300, current) || current != table || !ReadMemory(tag_at, check) || check != tag ||
        !ReadMemory(table + kReserveCount, verified) || verified != count) return {};
    return reserve;
}

}  // namespace decima
