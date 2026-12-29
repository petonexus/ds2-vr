// What the hands feel of the player's gun: a kick for each shot, and the magazine going out and in while it reloads. Its
// ticks go with the cargo's to the session's controllers.
#pragma once

#include <array>
#include <string>

#include "core/gun_feel.h"

namespace ds2 {

// Once per session frame, on the session's thread. The gun is held in the right hand, as the mod has it.
std::array<core::Tick, 2> GunTicks(core::FireInput input);
// Dry ticks sent to the mixer. Controller output is observed separately by the simulator.
std::uint64_t EmptyClicks();
std::uint64_t MagazineEnds();
std::string MagazineSample();

}  // namespace ds2