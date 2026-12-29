// Issue 141: a piece that he has just let go of, caught in the air by a hand that closes on it. The game has no such catch of his own
// throw. Its move into a slot asks nothing about flight, so the mod uses that one, as for a piece that comes off the body, and reads the
// slot afterwards. A piece that is not caught falls and lands as ever. With the live switch `cargo.catch` at 0
// nothing is taken, and only the report follows the piece.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/live.h"
#include "core/pose.h"
#include "decima/hand_cargo.h"

namespace ds2 {

void StartAirCatch(const live::Host& host);
void StopAirCatchLocked();

// Around the game's own release of a hand, on its thread: what the hand has before it, and that it has gone into the world after it.
struct LeavingPiece {
    std::uintptr_t player = 0, piece = 0;
    std::uint64_t id = decima::kNoPiece;
};
LeavingPiece PieceLeaving(const void* holding);
void NoteLetGo(const LeavingPiece& leaving);

// Before the pick-up try of a hand, on the game's thread: one look at the piece in the air, and it goes into the hand that catches it.
void CatchFromAir(const void* plugin, std::uint64_t now);
// The velocity of a throw, in model space, for this velocity of the hand.
core::Vec3 TossVelocity(core::Vec3 hand);
// Under the lock of the cargo hands: this empty hand may be about to catch, so its closing is for that and for nothing else.
bool MayCatchLocked(std::size_t side, std::uint64_t now);
// The ordinary pick-up leaves this one alone as long as it is in the air.
bool InTheAir(std::uint64_t id, std::uint64_t now);
std::string AirCatchReportLocked(std::uint64_t now);

}  // namespace ds2
