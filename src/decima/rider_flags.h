// What the game's word of action flags says of a rider, for a piece that he would take from the ground.
#pragma once

#include <optional>

#include "decima/camera_look.h"

namespace decima {

struct RiderFlags {
    ActionFlags* word = nullptr;  // that LookingAroundAside takes
    bool looking_around = false;  // SUBJECT_CAMERA, which first person raises and which shuts the pick-up out
    bool slow = false;            // CAN_PICKUP_LOWER_ACTION, which the states of a ride keep up while he stands or is slow
    bool board_on_back = false;   // HAS_COFFINBOARD, with which the game's look at the pieces gives up as well
};
std::optional<RiderFlags> ReadRiderFlags(const void* player) noexcept;

}  // namespace decima
