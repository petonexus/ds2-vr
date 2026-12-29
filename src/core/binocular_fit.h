// Largest uniform scale that keeps a rectangle inside the two eye frusta.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

#include "core/eyes.h"
#include "core/projection.h"

namespace core {

inline float BinocularFit(const EyePair& eyes, const std::array<Frustum, 2>& fields, Vec3 centre, Vec3 half_x, Vec3 half_y) {
    float scale = 1;
    for (int i = 0; i < 2; ++i) {
        const auto& eye = i ? eyes.right : eyes.left;
        const auto inverse = Conjugate(eye.orientation);
        const auto at = Rotate(inverse, centre - eye.position);
        const auto x = Rotate(inverse, half_x), y = Rotate(inverse, half_y);
        // At each edge of the eye the most exposed corner costs the sum of the two half extents along its inward normal.
        const auto fit = [&](Vec3 normal) {
            const float room = Dot(normal, at), extent = std::abs(Dot(normal, x)) + std::abs(Dot(normal, y));
            if (room > 0 && extent > room) scale = std::min(scale, room / extent);
        };
        const auto f = fields[i];
        constexpr float inset = .95f;  // leave a small margin even at the nose
        fit({1, 0, f.left * inset});
        fit({-1, 0, -f.right * inset});
        fit({0, 1, f.down * inset});
        fit({0, -1, -f.up * inset});
    }
    return scale;
}

}  // namespace core
