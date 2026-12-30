#pragma once

#include <array>
#include <optional>

#include "decima/gun_aim.h"

namespace decima {

// Tables for the fixed native probe. A verified weapon behavior must implement both count updates.
struct GunAmmoTables {
    std::uintptr_t weapon, magazine, parameters;
    std::array<std::uintptr_t, 4> behaviors;
};
std::optional<GunAmmoTables> ResolveGunAmmoTables() noexcept;

struct GunAmmo {
    std::uintptr_t entity;  // compared locally; reports use a session token
    std::uint16_t id;
    std::uint8_t state;
    std::uint32_t loaded, reserve, capacity;
    bool consumes_rounds, consumes_reserve;
    // Existence of the original entities in native reload slots. Unknown if their ownership cannot be verified.
    std::array<std::optional<bool>, 2> magazine;
    std::optional<std::uint32_t> magazine_count{};
    // Local identity only. The development report exposes a sequence, never native addresses.
    std::uintptr_t mode{}, parameters{};
    bool operator==(const GunAmmo&) const = default;
};

// Read only. Require the same weapon, behavior, ammo mode, counts and native part identity across the sample.
std::optional<GunAmmo> ReadGunAmmo(std::uintptr_t player, const GunTables& guns, const GunAmmoTables& types) noexcept;

// The same counts of a gun of any class that keeps them as the rifles do, a launcher too. ReadGunAmmo knows only the four classes that
// have a magazine for a hand, and a reload by hand is for those alone.
std::optional<GunAmmo> ReadGunRounds(std::uintptr_t player, const GunTables& guns, const GunAmmoTables& types) noexcept;

// Fills only the exact gun just made by a trial, a launcher too, and gives what it holds. For trials on
// save copies: a weapon that the game was asked to make comes empty. Nothing while another gun, or none, is in the hand.
// An opt-in reload trial also gets three spare rounds, only for a newly created empty gun with finite ammunition.
std::optional<std::uint32_t> LoadGun(std::uintptr_t player, const GunTables& guns, const GunAmmoTables& types,
                                     std::uint16_t model, std::uintptr_t made, bool reload_trial = false) noexcept;

}  // namespace decima
