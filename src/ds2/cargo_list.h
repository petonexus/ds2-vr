// All the cargo that he carries, for the list that his hand opens behind his back (issue 148). The game's thread reads it while the
// headset's thread shows it, for only the game's own thread may ask whether a piece fits his hand.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "core/cargo_facts.h"

namespace ds2 {

// Once per frame of the headset while the list is open, for this player. While it is asked for, the closing right hand belongs to
// the list and reaches for no other piece, on the ground or on him. With `vehicle` it is the load of the one beside him (issue 156).
void WantCargoList(std::uint64_t now, std::uintptr_t player, bool vehicle = false);
// The page with this row of all. Nothing before the game's thread has read it.
std::optional<core::CargoPage> CargoListNow(std::uint64_t now, unsigned lit);
// The piece of this row goes into the right hand, by the same move as an item of the wheel. False when it does not fit, and
// nothing happens.
bool TakeFromCargoList(std::uint64_t now, const core::CargoRow& row);

// On the game's thread, at the try of the right hand's pick-up part.
void FillCargoList(const void* plugin, std::uint64_t now);
// Under the lock of the cargo hands: whether the grip of the right hand is the list's.
bool CargoListHoldsLocked(std::uint64_t now);
std::string CargoListReportLocked(std::uint64_t now);  // as JSON

}  // namespace ds2
