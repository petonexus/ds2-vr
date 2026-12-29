#include "decima/weapon_guard.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "decima/memory.h"

namespace decima {

std::optional<WeaponHit> ReadWeaponHit(const void* attack) noexcept {
    const auto blow = ReadAttackDamage(attack);
    std::array<float, 3> strength{};
    if (!blow || !ReadMemory(reinterpret_cast<std::uintptr_t>(attack) + 0x90, strength) ||
        !std::ranges::all_of(strength, [](float value) { return std::isfinite(value); })) return {};
    return WeaponHit{*blow, strength};
}

bool WeaponCounted(const WeaponHit& before, const WeaponHit& after) noexcept {
    return before.blow.kind == after.blow.kind && (before.blow.channels != after.blow.channels || before.strength != after.strength);
}

}  // namespace decima
