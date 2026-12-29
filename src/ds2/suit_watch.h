// The player's own battery on the wrist, beside the stamina, so that the red rings on the gloves have a number and a name.
#pragma once

#include <cstdint>
#include <string>

#include "core/suit_battery.h"

namespace ds2 {

// From the thread that draws the wrist. Read ten times a second; another player starts over, and none has no battery.
core::SuitBattery FollowSuitBattery(const void* player, std::uint64_t now);
std::string SuitBatteryJson(std::uint64_t now);

}  // namespace ds2
