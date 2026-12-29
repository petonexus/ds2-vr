// Whether something has hold of the player now and the game asks him to press its button until it lets go. Read only.
#pragma once

#include <cstdint>

namespace decima {

// False too when the numbers are not what they should be. `player_entity` as for ReadBalance.
bool Clung(const void* player_entity) noexcept;

// The other native escape, selected only while the creature system has an active hold and this plugin owns the player's state.
bool ShakeOffHeld(const void* player_entity, const void* plugin) noexcept;
bool ShakeOffHeld(const void* player_entity, const void* plugin, std::uintptr_t module, const void* creatures) noexcept;
bool EscapeMove(std::uint8_t requested, bool hunters, bool creature) noexcept;

}  // namespace decima
