// How much it rains where the player is, by the game's own weather. DS2 1.10.89.0, see the hook map.
#pragma once

#include <cstdint>
#include <optional>

namespace decima::rain {

// The game's own test for rain asks for more than this.
inline constexpr float kFalls = .1f;

// The weather's number, 0 to 1. Nothing before a world is there, or when it is not what was read. From any thread. `image`: where the game is loaded.
std::optional<float> Amount(std::uintptr_t image) noexcept;
std::optional<float> Amount() noexcept;
bool Falls() noexcept;

}  // namespace decima::rain
