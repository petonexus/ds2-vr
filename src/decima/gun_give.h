// How the game puts a weapon into a slot of the player's inventory. Its save loader (0xEAA7C0) and its script call for a new
// weapon (0xE9AED0) empty the slot and then make the weapon there by its number; one it does not know leaves the slot empty.
#pragma once

#include <cstdint>

#include "decima/gun_aim.h"
#include "decima/signatures.h"

namespace decima {

using EmptyGunSlot = void(void* slot);
inline constexpr Signature kEmptyGunSlot{"Native inventory slot emptied",
    "48 89 74 24 10 57 48 83 EC 40 33 F6 66 C7 41 10 01 00 48 89 71 04 48 8B F9 89 71 0C 40 88 71 15"};
using FillGunSlot = void(void* slot, std::uint16_t model);
inline constexpr Signature kFillGunSlot{"Native inventory slot given a weapon",
    "40 57 41 54 48 81 EC 98 00 00 00 8B 05 ?? ?? ?? ?? 45 33 E4 4C 8B 1D ?? ?? ?? ?? 44 0F B7 D2"};

struct GunMaker {
    EmptyGunSlot* empty = nullptr;
    FillGunSlot* fill = nullptr;
};
struct GunTrade {
    enum Result { NotNow, Carried, NoGun, Done, Failed } result = NotNow;
    std::uint16_t was = 0;  // the gun that made room
    std::uintptr_t made = 0;  // identity only, never used as an address across updates
};

// Trades a long gun that the player carries for `to`: `from` itself, or with zero the first one, unless `to` is carried already. Only inside
// this inventory's own update, with nothing in the hand and the game's selector at rest. For trials on save copies: no scene has a sniper rifle.
GunTrade TradeLongGun(std::uintptr_t player, const GunTables& tables, std::uintptr_t inventory, const GunMaker& make,
                      std::uint16_t from, std::uint16_t to, std::uintptr_t previous) noexcept;

}  // namespace decima
