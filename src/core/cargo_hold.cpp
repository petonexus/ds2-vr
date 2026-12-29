#include "core/cargo_hold.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace core {
namespace {

using Three = std::array<float, 3>;

Three Of(Vec3 v) { return {v.x, v.y, v.z}; }

// A box from corner to corner, in its own axes.
struct Corners {
    Three low, high;
    float Side(std::size_t axis, float at) const { return at - low[axis] < high[axis] - at ? low[axis] : high[axis]; }
};

float Distance(const Three& a, const Three& b) { return Length({a[0] - b[0], a[1] - b[1], a[2] - b[2]}); }

Three ToEdge(const Three& point, const Corners& box) {
    Three best{};
    float nearest = -1;
    for (std::size_t along = 0; along < 3; ++along) {  // the edges that run along this axis
        Three at{};
        for (std::size_t i = 0; i < 3; ++i)
            at[i] = i == along ? std::clamp(point[i], box.low[i], box.high[i]) : box.Side(i, point[i]);
        const float gap = Distance(point, at);
        if (nearest < 0 || gap < nearest) nearest = gap, best = at;
    }
    return best;
}

// Where a hand at this point touches the box from outside: the nearest point of its surface.
Three ToSurface(const Three& point, const Corners& box) {
    Three at{};
    bool inside = true;
    for (std::size_t i = 0; i < 3; ++i) {
        at[i] = std::clamp(point[i], box.low[i], box.high[i]);
        inside = inside && at[i] == point[i];
    }
    if (!inside) return at;
    std::size_t face = 0;
    for (std::size_t i = 1; i < 3; ++i)
        if (std::abs(point[i] - box.Side(i, point[i])) < std::abs(point[face] - box.Side(face, point[face]))) face = i;
    at[face] = box.Side(face, point[face]);
    return at;
}

bool Inside(const Three& point, const Corners& box) {
    for (std::size_t i = 0; i < 3; ++i) if (!(point[i] >= box.low[i] && point[i] <= box.high[i])) return false;
    return true;
}

// Whether a hand spans the face that this point of the surface lies on.
bool Narrow(const Three& touched, const Corners& box) {
    const auto wide = [&](std::size_t axis) { return box.high[axis] - box.low[axis]; };
    for (std::size_t i = 0; i < 3; ++i)
        if ((touched[i] == box.low[i] || touched[i] == box.high[i]) && std::min(wide((i + 1) % 3), wide((i + 2) % 3)) <= kHandSpan) return true;
    return false;
}

Three Into(Vec3 point, const CargoBox& box) {
    const auto from = point - box.at;
    return {Dot(from, box.right), Dot(from, box.forward), Dot(from, box.up)};
}

Vec3 OutOf(const Three& at, const CargoBox& box) { return box.at + box.right * at[0] + box.forward * at[1] + box.up * at[2]; }

}  // namespace

Vec3 NearestOn(Vec3 point, const CargoBox& box) {
    return OutOf(ToSurface(Into(point, box), {Of(box.low), Of(box.high)}), box);
}

Vec3 NearestEdge(Vec3 point, const CargoBox& box) {
    return OutOf(ToEdge(Into(point, box), {Of(box.low), Of(box.high)}), box);
}

Vec3 NearestOnHandle(Vec3 point, const CargoBox& box, Vec3 handle) {
    const Corners corners{Of(box.low), Of(box.high)};
    auto bar = Into(handle, box);
    const auto out = [&](std::size_t axis) { return std::max(corners.low[axis] - bar[axis], bar[axis] - corners.high[axis]); };
    std::size_t face = 0;
    for (std::size_t i = 1; i < 3; ++i) if (out(i) > out(face)) face = i;
    const auto wide = [&](std::size_t axis) { return corners.high[axis] - corners.low[axis]; };
    const std::size_t a = (face + 1) % 3, b = (face + 2) % 3, along = wide(a) >= wide(b) ? a : b;
    const float half = std::min(kHandleHalf, wide(along) / 5);
    bar[along] += std::max(-half, std::min(half, Into(point, box)[along] - bar[along]));
    return OutOf(bar, box);
}

std::optional<CargoGrip> ChooseCargoGrip(Vec3 palm, std::optional<Vec3> glove, const CargoBox& box, std::optional<Vec3> handle) {
    std::optional<CargoGrip> grip;
    if (handle) {
        const auto to = [&](Vec3 hand) { return Length(NearestOnHandle(hand, box, *handle) - hand); };
        const float gap = std::min(to(palm), glove ? to(*glove) : INFINITY);
        if (gap <= kHandleReach) return CargoGrip{CargoGrip::By::Handle, *handle, gap};
    }
    const Corners corners{Of(box.low), Of(box.high)};
    constexpr float kPalmFirst = .01f;  // the piece comes to the palm, so knuckles as near an edge do not choose another place on it
    for (const auto& hand : {std::optional(palm), glove}) {
        if (!hand || !(CargoGap(*hand, box) <= kGloveTouch)) continue;
        const auto own = Into(*hand, box);
        const auto touched = ToSurface(own, corners);
        const auto edge = ToEdge(touched, corners);
        const float gap = Distance(touched, edge);
        const bool within = Inside(own, corners) && Distance(own, ToEdge(own, corners)) <= kInsideReach;
        if ((gap <= kEdgeReach || within || Narrow(touched, corners)) && (!grip || gap < grip->gap - kPalmFirst)) grip = CargoGrip{CargoGrip::By::Edge, OutOf(edge, box), gap};
    }
    return grip;
}

Pose Inverse(const Pose& pose) {
    const auto back = Conjugate(pose.orientation);
    return {back, Rotate(back, pose.position) * -1};
}

Pose StackedAsTaken(const Pose& hook, const Pose& taken) { return Placed(Inverse(hook), taken); }

}  // namespace core
