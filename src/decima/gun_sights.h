// The optics on top of a gun. The player aims by the barrel and the mod's own dot, so a scope only stands in the way of the
// eye. In most models it is a mesh part of its own, and the game shows or hides it to tell the levels of a gun apart.
#pragma once

#include <cstdint>

#include "decima/gun_magazine.h"

namespace decima {

// Hides the optics that the player's gun shows and says which of its parts they were, a bit each. Call on the thread of the gun's update, with its behaviour,
// in every update: the game lights the glass again each time the gun is drawn. Iron sights stay.
std::uint64_t HideOptics(const void* behaviour, const Gun& gun, const MagazineTables& tables) noexcept;

// Shows those parts of that gun again: the game does not do it by itself, not even when the gun is drawn next. On the thread
// of the game, for a gun that the player still carries. False while its model is not there to be asked.
bool ShowOptics(const Gun& gun, std::uint64_t parts, const MagazineTables& tables) noexcept;

// The sniper rifles. Their scope is part of the body, and the player looks through the mod's own instead.
constexpr bool HasScope(std::uint16_t gun) noexcept { return gun >= 24 && gun <= 27; }

// The heavy machine gun has an update of its own, with the arguments of kGunUpdate.
inline constexpr Signature kHeavyGunUpdate{
    "Heavy machine gun update, virtual slot 32",
    "48 89 5C 24 10 48 89 74 24 18 57 48 83 EC 20 4C 63 89 A0 05 00 00 48 8D 79 50"};

}  // namespace decima
