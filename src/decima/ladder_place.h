// The ladder that the player is on, from the action that keeps them there (DSPlayerEludeActionPlugin).
#pragma once

#include <cstdint>
#include <optional>

#include "decima/arm_pose.h"
#include "decima/hand_state.h"

namespace decima {

struct LadderPlace {
    BodyFrame frame;  // of its foot, midway between its rails: right along the rungs, up along the rails
    float width = 0, length = 0;  // metres: between the rails, zero when that is not known, and from end to end
    float rung = 0;     // from the foot up to where the game aims the bone of a hand for one of the rungs
    int stands = 0;     // 1 on the end that this counts from, -1 on the other, where it counts from the top, or 0 when unknown
};

struct LadderTables {
    HandTables hands;
    std::uintptr_t plugin;
    std::uintptr_t objects = 0;  // where the game keeps the address of its tables of placed things
};
// Only in the build whose types these are.
std::optional<LadderTables> ResolveLadderTables() noexcept;
// Nothing away from a ladder, or while the game takes the player off one of its ends.
std::optional<LadderPlace> ReadLadder(std::uintptr_t player, const LadderTables& tables) noexcept;

}  // namespace decima
