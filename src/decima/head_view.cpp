#include "decima/head_view.h"

#include <cmath>

namespace decima {
namespace {

using Axis = std::array<float, 3>;
core::Vec3 Vector(Axis v) { return {v[0], v[1], v[2]}; }

bool Orthonormal(const ViewFrustum& view) {
    const auto r = Vector(view.axis_right);
    const auto f = Vector(view.axis_forward);
    const auto u = Vector(view.axis_up);
    constexpr float epsilon = 0.001f;
    return std::abs(core::Length(r) - 1) < epsilon && std::abs(core::Length(f) - 1) < epsilon &&
           std::abs(core::Length(u) - 1) < epsilon && core::Length(core::Cross(r, f) - u) < epsilon &&
           core::Length(core::Cross(f, u) - r) < epsilon;
}

}  // namespace

std::optional<ViewFrustum> TransformView(const ViewFrustum& native, const core::Pose& delta) noexcept {
    const auto q = delta.orientation;
    const float norm = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (!Orthonormal(native) || !std::isfinite(norm) || std::abs(norm - 1) > 0.001f) return {};

    // Tracking +X is right, +Y is up and -Z is forward. Position is already relative to the neutral
    // pose, so it is expressed in the native basis before this frame's local head rotation.
    const auto world = [&](core::Vec3 local) {
        Axis result{};
        for (int i = 0; i < 3; ++i) {
            result[i] = native.axis_right[i] * local.x + native.axis_up[i] * local.y - native.axis_forward[i] * local.z;
        }
        return result;
    };
    ViewFrustum view = native;
    const auto offset = world(delta.position);
    for (int i = 0; i < 3; ++i) {
        view.position[i] += static_cast<double>(offset[i]);
        if (!std::isfinite(view.position[i])) return {};
    }
    const float scale = 1 / std::sqrt(norm);
    const core::Quat unit{q.x * scale, q.y * scale, q.z * scale, q.w * scale};
    view.axis_right = world(core::Rotate(unit, {1, 0, 0}));
    view.axis_forward = world(core::Rotate(unit, {0, 0, -1}));
    view.axis_up = world(core::Rotate(unit, {0, 1, 0}));
    return view;
}

std::optional<ViewFrustum> TrackHead(const ViewFrustum& native, const core::Pose& delta) noexcept {
    // Separate the twist about tracking up before applying the native pitch. Otherwise looking
    // sideways transfers the game's downward camera tilt into a roll of the horizon.
    const auto q = delta.orientation;
    if (q.y == 0) return TransformView(native, delta);
    const float norm = std::hypot(q.y, q.w);
    if (!std::isfinite(norm) || norm < 1.e-6f) return {};
    const core::Quat yaw{0, q.y / norm, 0, q.w / norm};
    const auto remaining = core::Multiply(core::Conjugate(yaw), q);
    auto view = TransformView(native, {remaining, delta.position});
    if (!view) return {};
    const auto turn = [&](Axis& axis) {
        const auto v = core::Rotate({0, 0, yaw.y, yaw.w}, Vector(axis));
        axis = {v.x, v.y, v.z};
    };
    turn(view->axis_right);
    turn(view->axis_forward);
    turn(view->axis_up);
    return view;
}

std::optional<core::Quat> TurnBetween(const ViewFrustum& from, const ViewFrustum& to) noexcept {
    if (!Orthonormal(from) || !Orthonormal(to)) return {};
    const auto local = [&](Axis axis) {
        const auto v = Vector(axis);
        return core::Vec3{core::Dot(v, Vector(from.axis_right)), core::Dot(v, Vector(from.axis_up)),
                          -core::Dot(v, Vector(from.axis_forward))};
    };
    return core::FromAxes(local(to.axis_right), local(to.axis_up), local(to.axis_forward) * -1);
}

}  // namespace decima
