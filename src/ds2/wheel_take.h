// An item chosen with X in the wheel of tools: the packed piece itself goes into his right hand, as cargo that he can put down
// or throw. The piece leaves the back as in a reach over the shoulder, by the game's own move between slots.
#pragma once

#include <cstdint>
#include <string>

#include "core/gear_list.h"

namespace ds2 {

// Asks for this piece of the player's own load. The right hand takes it as soon as it is back from the wheel, within half a second or
// never. No piece says in the log that the game kept it. With `off_vehicle` it lies on the vehicle beside him, vehicle_list.h.
void TakeFromWheel(std::uint64_t now, std::uintptr_t player, std::uintptr_t piece, std::uint64_t id, bool off_vehicle = false);
// On the game's thread, before the try of the right hand's pick-up part.
void BringFromWheel(const void* plugin, std::uint64_t now);
void NoteWheel(const std::string& text);  // one line in the log
void NoteTools(const core::GearList& rows);  // which tools the wheel shows, and which he carries and the game does not offer, by model ID

}  // namespace ds2
