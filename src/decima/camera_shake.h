// The game's camera shake (DS2 1.10.89.0). See the hook map, "Post effects in the headset".
#pragma once

#include <cstdint>

#include "decima/signatures.h"

namespace decima::shake {

inline constexpr Signature kEvaluate{"Camera shake evaluation", "48 89 5C 24 18 48 89 74 24 20 57 41 55 41 57 48 81 EC B0 01 00 00"};
// The game calls it every frame for its view's camera (follower 0) and for a camera follower entity (follower 1); it writes a
// 4x4 row-major matrix of 16 floats (translation in the last row) that the caller composes into the camera, and a factor on the
// camera's field of view. With no shake the game leaves the identity and 1.
using Evaluate = void(void* unused, std::uint32_t layer, const float* forward, const double* position, float multiplier, float* matrix,
                      float* lens, char follower);

// Writes the identity matrix and a lens factor of 1, each only when its pointer is not null.
void NoShake(float* matrix, float* lens) noexcept;

}  // namespace decima::shake
