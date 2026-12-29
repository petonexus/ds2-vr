// A box off the truck or the motorcycle beside him (issue 156): his empty right hand comes to the bed or the rack and rests there, and
// the list of cargo_list.h opens with the load of the vehicle. The stick and the grip are those of that list, and the box goes into
// the right hand by the same move as an item of the wheel. A hand at the door is not at the bed, and gets in as always.
//
// To take the issue out: this file and its source, and the lines with `vehicle` in cargo_list, cargo_view and wheel_take.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "decima/hand_cargo.h"

namespace ds2 {

// Any thread: whether the right hand is at the bed now, and whether it came there empty and has rested. Neither while boxes may not move.
struct AtVehicle {
    bool at = false, rested = false;
};
AtVehicle RightHandAtVehicle(std::uint64_t now);

// Both on the game's thread. The pieces on the vehicle beside him, as many as there is room for; and one of them into his right hand:
// why it stays there, or null once the hand has it.
std::size_t PiecesOnVehicle(std::uint64_t now, std::span<decima::WornPiece> found);
const char* TakeOffVehicle(std::uint64_t now, std::uintptr_t player, std::uintptr_t piece, std::uint64_t id);

}  // namespace ds2
