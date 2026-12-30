// A piece on the ground beside the motorcycle or the board, which the game takes from there with a button of its own (issue 146). In
// first person its gates are shut, because looking around raises a flag that they ask. On foot the mod keeps that flag down while they
// are asked (ds2/steering.cpp). A low grip on the board can also tap that button while the game offers only this pickup.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "core/ride_piece.h"
#include "core/rumble.h"
#include "decima/camera_look.h"

namespace ds2 {

// While a hand of the game tries to take a piece, which ds2/hand_cargo.cpp marks. The gates of a hand are asked for much more than
// that, and on a ride all the rest stays as the game has it.
inline thread_local int g_hand_tries = 0;
struct HandTries {
    HandTries() { ++g_hand_tries; }
    ~HandTries() { --g_hand_tries; }
    HandTries(const HandTries&) = delete;
    HandTries& operator=(const HandTries&) = delete;
};

// The flags to keep down for a gate of a pick-up that asks for them: the rider's own, on the motorcycle or the board, seen from his
// own eyes, and only while the game lets a rider pick up at all, which is when he stands or is slow. Otherwise null.
decima::ActionFlags* RidePickupFlags(decima::ActionFlags* asked);

// What each hand is to feel of a piece beside the ride since the last call. The XR thread's alone, once a frame.
std::array<core::Tick, 2> TakeRidePickupTicks(std::uint64_t now);
// Whether that look, not older than half a second, had a piece that he can take.
bool RidePieceBeside(std::uint64_t now);
// Current offer only, before the XR frame sends its pad.
std::optional<core::BoardPiece> BoardPieceNow();
// For `arms inputs`: the ride, the flags that decide, and the piece that the game offers.
std::string RidePickupReport();

}  // namespace ds2
