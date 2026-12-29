// The haze that rain lays over the world: a fog of its own beside the weather's other fog. DS2 1.10.89.0, see the hook map.
#pragma once

#include <cstddef>
#include <cstring>
#include <cmath>

#include "decima/signatures.h"

namespace decima::rain_haze {

// Fills the 0x180 bytes of shader constants of the rain's fog from the weather's fog settings, for the near volume and for the far
// haze alike. Without settings it leaves zeros.
using Fill = void(void* state, const void* settings, void* constants);
inline constexpr Signature kFill{"Rain haze constants",
    "48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 20 57 48 81 EC 90 00 00 00 48 8B 05 ?? ?? ?? ?? 49 8B D8 48 8B FA 48 8B E9 33 D2 41 B8 80 01 00 00"};

inline constexpr std::size_t kRate = 0x10;  // of the constants, a float: how much light a metre of the haze takes, at the full rain
inline constexpr float kLeft = .25f;        // of it, in the headset

// Thins the haze that was just filled in. Where it stands, its colour and the other fog of the weather stay the game's.
inline bool Thin(void* constants) noexcept {
    float rate = 0;
    auto* at = static_cast<std::byte*>(constants) + kRate;
    std::memcpy(&rate, at, sizeof rate);
    if (!std::isfinite(rate) || !(rate > 0)) return false;
    rate *= kLeft;
    std::memcpy(at, &rate, sizeof rate);
    return true;
}

}  // namespace decima::rain_haze
