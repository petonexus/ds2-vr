// A box that he holds, onto the truck or the motorcycle beside him (issue 145). Held at the bed or at the rack it pulses once when the
// game has room for it, and opening the hand there loads it. Everywhere else the hand puts it on the ground, as always.
//
// To take the issue out: this file and its source, their four lines in hand_cargo.cpp, and Letting::Load.
#pragma once

#include <cstddef>
#include <cstdint>

namespace ds2 {

struct HandsNow;

// With each new pose, under the lock of the cargo hands and after FeelLimbs: where this hand and its box are at the vehicle.
void FeelBedLocked(std::uint64_t now, const HandsNow& hands, std::size_t side);
// Whether opening this hand now loads its box.
bool LoadsLocked(std::size_t side);
// Whether a grip of this hand is nobody's: it is at the bed, or has just loaded a box and not left yet. The game would take the same
// button for getting into the vehicle.
bool BedKeepsLocked(std::size_t side, std::uint64_t now);
// On the game's thread, before the update of the holding part. A box that the vehicle does not take any more goes down.
void LoadHeld(void* holding, std::uintptr_t player, int side, std::uint64_t id);

}  // namespace ds2
