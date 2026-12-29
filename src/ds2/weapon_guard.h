// A blow that the weapon in the hands stopped, the taut cord above all (issue 144), as a jolt in both hands. It only watches the
// game's own guard: no button is pressed, and while the game's data gives the cord no guard nothing here is ever called.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "core/rumble.h"

namespace live { struct Host; }

namespace ds2 {

void StartWeaponGuard(const live::Host& host);
// For the left and the right hand, once. From the session's thread.
std::array<core::Tick, 2> TakeWeaponGuardTicks(std::uint64_t now);
// How many hits the game gave to the weapon's guard, how many of them it made smaller, how many were felt, and the last one.
std::string WeaponGuardJson();

}  // namespace ds2
