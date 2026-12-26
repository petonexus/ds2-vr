// From a point in the world to its place in an eye's picture.
#pragma once

#include <array>
#include <cmath>

#include "core/pose.h"

namespace core {

// Row by row, for column vectors: clip = projection * view * world.
struct Mat4 {
    std::array<std::array<float, 4>, 4> m{};
};

struct Vec4 {
    float x = 0, y = 0, z = 0, w = 0;
};

inline Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 product;
    for (int row = 0; row < 4; ++row) {
        for (int column = 0; column < 4; ++column) {
            for (int k = 0; k < 4; ++k) product.m[row][column] += a.m[row][k] * b.m[k][column];
        }
    }
    return product;
}

inline Vec4 operator*(const Mat4& a, Vec4 v) {
    const auto row = [&](int i) { return a.m[i][0] * v.x + a.m[i][1] * v.y + a.m[i][2] * v.z + a.m[i][3] * v.w; };
    return {row(0), row(1), row(2), row(3)};
}

// A box of this size at this pose, from a cube of side 1 around the origin.
inline Mat4 Place(const Pose& pose, Vec3 size) {
    const Vec3 x = Rotate(pose.orientation, {size.x, 0, 0});
    const Vec3 y = Rotate(pose.orientation, {0, size.y, 0});
    const Vec3 z = Rotate(pose.orientation, {0, 0, size.z});
    const Vec3 p = pose.position;
    return {{{{x.x, y.x, z.x, p.x}, {x.y, y.y, z.y, p.y}, {x.z, y.z, z.z, p.z}, {0, 0, 0, 1}}}};
}

// The world as seen from an eye: +X right, +Y up, -Z forward.
inline Mat4 ViewFrom(const Pose& eye) {
    const Vec3 x = Rotate(eye.orientation, {1, 0, 0});
    const Vec3 y = Rotate(eye.orientation, {0, 1, 0});
    const Vec3 z = Rotate(eye.orientation, {0, 0, 1});
    const auto row = [&](Vec3 axis) {
        const Vec3 p = eye.position;
        return std::array<float, 4>{axis.x, axis.y, axis.z, -(axis.x * p.x + axis.y * p.y + axis.z * p.z)};
    };
    return {{{row(x), row(y), row(z), {0, 0, 0, 1}}}};
}

// The tangents of an eye's field of view. Left and down are negative; a headset's eye is not symmetric.
struct Frustum {
    float left = -1, right = 1, down = -1, up = 1;
};

inline Frustum FrustumFromAngles(float left, float right, float down, float up) {
    return {std::tan(left), std::tan(right), std::tan(down), std::tan(up)};
}

// Depth runs from 1 at the near plane to 0 at infinity, as the engine does it.
inline Mat4 Project(Frustum f, float near_plane) {
    const float width = f.right - f.left, height = f.up - f.down;
    return {{{{2 / width, 0, (f.right + f.left) / width, 0},
              {0, 2 / height, (f.up + f.down) / height, 0},
              {0, 0, 0, near_plane},
              {0, 0, -1, 0}}}};
}

}  // namespace core
