// The guard with what is in the hands, the taut cord first of all (issue 144). For each hit the game asks this one while the data of
// the weapon allows a guard (WeaponGuard::allowed), and that of the arms otherwise (0xE777B3): never both.
#pragma once

#include <array>
#include <optional>

#include "decima/guard_damage.h"

namespace decima {

// The same arguments as GuardDamage: the owner first in the context, then the hit.
inline constexpr Signature kWeaponGuardReducer{
    "Weapon guard damage reduction", "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B F2 48 8B D9 E8 ?? ?? ?? ?? 33 FF"};

// All that a weapon's four rates act on.
struct WeaponHit {
    AttackDamage blow;
    std::array<float, 3> strength;
};

std::optional<WeaponHit> ReadWeaponHit(const void* attack) noexcept;
// The game says nowhere whether the weapon counted. It makes the hit smaller only when it did.
bool WeaponCounted(const WeaponHit& before, const WeaponHit& after) noexcept;

}  // namespace decima
