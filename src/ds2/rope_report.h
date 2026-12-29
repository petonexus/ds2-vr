// What the mod knows of the rope that the player holds: for the reply to an arms sample, for the legs and for the status.
#pragma once

#include <cstdint>
#include <optional>

#include "core/json.h"
#include "decima/hand_state.h"
#include "ds2/wall_feet.h"

namespace ds2 {

// For a player whose action is the rope. Where he is goes along only while he is attached to it.
void AddRope(core::Json& reply, std::uintptr_t player, std::uint64_t now);

// The rock before a player who climbs it by a rope with walking steps. Against a wall and hanging free the game sets the feet itself.
// Once for each pose, also without a rope: the feet need a moment to go back.
std::optional<Wall> RopeWall(std::uintptr_t player, const std::optional<decima::HandState>& held, std::uint64_t now) noexcept;

// What that found last, for the status. Nothing once it is a second old. Any thread may ask.
struct RopeSeen {
    int mode = -1;        // what the game does with the player on the rope, -1 without one
    int slope = -1;       // the degrees of the ground that the rope found under him, -1 for none
    int wall = -1;        // and of the rock ahead of him
    bool climbs = false;  // whether that is a climb, which takes the feet to the rock
};
RopeSeen LastRope(std::uint64_t now) noexcept;

}  // namespace ds2
