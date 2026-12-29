// The pod, the canteen and the rest of what he wears go out of sight with his body while only his hands are drawn.
#pragma once

#include <cstdint>
#include <string>

#include "core/live.h"

namespace ds2 {

void StartWornRow(const live::Host& host);
void StopWornRow();
// Out of sight until that tick. The game shows them again by itself in the frame after it.
void HideWornRow(std::uint64_t until);
std::string DescribeWornRow();  // `vehicle_fade.gloves.worn`

}  // namespace ds2
