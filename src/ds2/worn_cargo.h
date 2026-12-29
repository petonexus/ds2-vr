// A piece that the player wears on an upper arm or at his waist, taken off by the hand that closes at it (issue 70). The game
// has the move between two of its slots, and no gesture of its own for this one: there it is a line of the cargo menu.
#pragma once

#include <cstdint>
#include <optional>

#include "core/hand_grab.h"
#include "core/pose.h"
#include "decima/arm_pose.h"
#include "decima/hand_cargo.h"

namespace ds2 {

struct HandsNow;
struct WornTouch {
    decima::WornPiece piece;
    core::CargoBox box;  // in the space of the palms, which is the body's
    float gap;           // from the hand to it
};
// The worn piece nearest to this hand, 0 left and 1 right, within its reach. No hand reaches its own upper arm.
std::optional<WornTouch> WornAt(std::uintptr_t player, int side, core::Vec3 palm, std::optional<core::Vec3> glove, const decima::BodyFrame& body);
// With each new pose, under the lock of the cargo hands: what else a hand is at as it closes, the canteen or the holster.
void NoteHipLocked(const HandsNow& hands, std::size_t side);
// Whether this closing is for the worn piece. At the canteen or the holster only while he looks at it, and once left it stays.
bool MeansWorn(int side, const WornTouch& worn);
// On the game's thread, for an empty hand that has just closed: the piece goes into it at once. False when it stayed where it was.
bool TakeOffTheBody(std::uintptr_t player, int side, const WornTouch& worn, core::Vec3 palm, std::optional<core::Vec3> glove, std::uint64_t now);

}  // namespace ds2
