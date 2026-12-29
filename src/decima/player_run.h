#pragma once

#include <cstdint>
#include <optional>

#include "core/run_press.h"

namespace decima {

// Whether the player runs, and whether the click of the stick now boosts the run, as some equipment does, and does not end it,
// and whether he crouches. Nothing when the memory is not the player's.
std::optional<core::RunWord> ReadPlayerRun(std::uintptr_t player) noexcept;
std::optional<core::RunWord> ReadPlayerRun(std::uintptr_t player, std::uintptr_t parameters_table) noexcept;

}  // namespace decima
