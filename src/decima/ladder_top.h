// The way off the top of a ladder, as the action that keeps the player there decides it (DSPlayerEludeActionPlugin).
#pragma once

#include <cstdint>
#include <optional>

#include "decima/signatures.h"

namespace decima {

// Asked only from 0xFCB970, on the thread that updates the player, once a step up would end past the last rungs and no edge well over
// the end has taken him (0xFCCA60).
using LadderExit = bool(void* plugin);
// Straight ahead, if a ball of 0.3 m goes there from the end of the ladder: exit 5. Else it only shows the button for a jump.
inline constexpr Signature kLadderFrontExit{
    "Ladder: off the top straight ahead",
    "48 89 5C 24 10 55 48 8D AC 24 40 FF FF FF 48 81 EC C0 01 00 00 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 45 60 48 8B D9 E8 ?? ?? ?? ?? 84 C0"};

// What stands before him at the end of the ladder. Nothing unless `plugin` is that action and is his.
struct LadderEnd {
    bool ahead_blocked = false;   // the game has just refused the way straight ahead
    bool edge = false;            // the ledge sensor has an edge, and not one of the ladder itself
    double edge_height = 0;       // of that, in the world
};
std::optional<LadderEnd> ReadLadderEnd(const void* plugin, const void* player) noexcept;

}  // namespace decima
