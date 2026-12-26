// Poses in OpenXR axes: right-handed, +X right, +Y up, -Z forward. Distances in metres.
#pragma once

#include <cmath>

namespace core {

struct Vec3 {
    float x = 0, y = 0, z = 0;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 v, float s) { return {v.x * s, v.y * s, v.z * s}; }
inline Vec3 Cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float Length(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

// Unit quaternion.
struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
};

inline Vec3 Rotate(Quat q, Vec3 v) {
    const Vec3 u{q.x, q.y, q.z};
    const Vec3 t = Cross(u, v) * 2.0f;
    return v + t * q.w + Cross(u, t);
}

// `a` after `b`: Rotate(Multiply(a, b), v) is Rotate(a, Rotate(b, v)).
inline Quat Multiply(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat Conjugate(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }

// From `a` toward `b` by `part`, the shorter way. Nearly even in speed while the two are less than a right angle apart.
inline Quat Between(Quat a, Quat b, float part) {
    const float to = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -part : part, from = 1 - part;
    const Quat q{a.x * from + b.x * to, a.y * from + b.y * to, a.z * from + b.z * to, a.w * from + b.w * to};
    const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return {q.x / length, q.y / length, q.z / length, q.w / length};
}

// The rotation that takes +X, +Y and +Z to three perpendicular unit axes with z = x cross y.
inline Quat FromAxes(Vec3 x, Vec3 y, Vec3 z) {
    const float trace = x.x + y.y + z.z;
    Quat q;
    if (trace > 0) q = {y.z - z.y, z.x - x.z, x.y - y.x, 1 + trace};
    else if (x.x > y.y && x.x > z.z) q = {1 + x.x - y.y - z.z, x.y + y.x, z.x + x.z, y.z - z.y};
    else if (y.y > z.z) q = {x.y + y.x, 1 + y.y - x.x - z.z, y.z + z.y, z.x - x.z};
    else q = {z.x + x.z, y.z + z.y, 1 + z.z - x.x - y.y, x.y - y.x};
    const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return {q.x / length, q.y / length, q.z / length, q.w / length};
}

struct Pose {
    Quat orientation;
    Vec3 position;
};

// A pose given in the axes of `parent`.
inline Pose Placed(const Pose& parent, const Pose& child) {
    return {Multiply(parent.orientation, child.orientation), parent.position + Rotate(parent.orientation, child.position)};
}

}  // namespace core
