#include "decima/eye_pair.h"

#include <algorithm>

#include "decima/head_view.h"

namespace decima {
namespace {

// The game draws nothing nearer than 20 cm, which cuts through the player's own arms. A hand can come this near an eye.
constexpr float kNearest = 0.05f;

std::optional<ViewFrustum> ProjectEye(const ViewFrustum& head, const core::Pose& local, core::Frustum f, bool own_near) {
    auto view = TransformView(head, local);
    if (!view) return {};
    const float near = own_near ? head.near_plane : std::min(head.near_plane, kNearest);
    view->near_plane = near;
    view->left = f.left * near;
    view->right = f.right * near;
    view->bottom = f.down * near;
    view->top = f.up * near;
    if (!(view->left < 0 && view->right > 0 && view->bottom < 0 && view->top > 0) ||
        !std::isfinite(view->right - view->left) || !std::isfinite(view->top - view->bottom)) return {};
    return view;
}

}  // namespace

std::optional<EyeViews> BuildEyePair(const ViewFrustum& head, const core::EyePair& eyes,
                                     const std::array<core::Frustum, 2>& fields, bool own_near) noexcept {
    if (head.projection_mode != 0 || !std::isfinite(head.far_plane) ||
        !(head.near_plane > 0 && head.near_plane < head.far_plane)) return {};
    // Reject room-space inputs, inverted stereo and a broken origin before constructing either eye.
    const auto l = eyes.left.position;
    const auto r = eyes.right.position;
    const bool at_head = l.x == 0 && l.y == 0 && l.z == 0 && r.x == 0 && r.y == 0 && r.z == 0;
    const bool ordered = l.x < 0 && r.x > 0 && core::Length(l + r) < 0.001f && core::Length(r - l) < 0.2f;
    if (!at_head && !ordered) return {};
    const auto left = ProjectEye(head, eyes.left, fields[0], own_near);
    const auto right = ProjectEye(head, eyes.right, fields[1], own_near);
    if (!left || !right) return {};
    return EyeViews{*left, *right};
}

}  // namespace decima
