#pragma once

#include <cstdint>

namespace decima {

// Whether the crouch button held down holds the player's breath now. The game allows it through the whole of the ordinary walk,
// standing or crouched, and not in its other actions, with an aim or during a reload.
bool BreathHoldOpen(std::uintptr_t player) noexcept;
bool BreathHoldOpen(std::uintptr_t player, std::uintptr_t parameters_table) noexcept;
// Whether the game holds it now.
bool BreathHeld(std::uintptr_t player) noexcept;
bool BreathHeld(std::uintptr_t player, std::uintptr_t parameters_table) noexcept;

}  // namespace decima
