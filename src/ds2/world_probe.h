#pragma once

#include <cstddef>
#include <string_view>

namespace ds2 {

// "world structures [metres]": what stands near the player, from the game's own list. "world weapons": the guns of the vehicle that he
// drives. Both only read.
bool WorldProbeCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
