// The graphics options of a game played in VR: what two eyes cannot take is off, and nothing is written over the player's own.
#pragma once

#include <array>
#include <string>

namespace ds2vr {

// Call it before the game loads its options. False, with the reason, when the places are not the known ones.
bool PrepareGraphics(std::string& why, const std::array<int, 8>* ultra = nullptr);

}  // namespace ds2vr
