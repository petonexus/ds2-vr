#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "core/rumble.h"

namespace live { struct Host; }

namespace ds2 {

void StartGuardProbe(const live::Host& host);
void StopGuardProbe();
std::string GuardImpactReport();
// A close blow on the player's guard, for the left and the right hand, once. From the session's thread.
std::array<core::Tick, 2> TakeGuardTicks(std::uint64_t now);
// How many hits of each kind the player took: without a guard, softened by it, stopped by it, and felt by the hands.
std::string GuardHitsJson();

}  // namespace ds2
