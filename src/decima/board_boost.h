// Whether the turbo of the coffin board under the local player is on, and how the game's option takes its button.
#pragma once

#include <cstdint>
#include <optional>

#include "core/board_boost.h"

namespace decima {

// `state` is the riding plugin's Drive state, as for `DrivenVehicle`. Nothing for a truck, a motorcycle, another player, or memory
// that does not fit together.
std::optional<core::BoostWord> ReadBoardBoost(const void* state, const void* player) noexcept;
std::optional<core::BoostWord> ReadBoardBoost(const void* state, const void* player, std::uintptr_t base) noexcept;

}  // namespace decima
