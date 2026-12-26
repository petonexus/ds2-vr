#include "core/projection.h"

#include <cmath>
#include <cstdio>

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

// Where a point lands in the picture: -1 to 1 from left to right and from bottom to top, and its depth.
core::Vec3 Land(const core::Mat4& clip_from_world, core::Vec3 point) {
    const core::Vec4 clip = clip_from_world * core::Vec4{point.x, point.y, point.z, 1};
    return {clip.x / clip.w, clip.y / clip.w, clip.z / clip.w};
}

constexpr core::Frustum kLopsided{-1.2f, 0.8f, -1.1f, 0.9f};  // like a left eye: it sees more to its own side

void EdgesOfTheViewAreEdgesOfThePicture() {
    const core::Mat4 projection = core::Project(kLopsided, 0.1f);
    const core::Vec3 bottom_left = Land(projection, {-1.2f * 3, -1.1f * 3, -3});
    const core::Vec3 top_right = Land(projection, {0.8f * 3, 0.9f * 3, -3});
    Check(Near(bottom_left.x, -1) && Near(bottom_left.y, -1), "the bottom left of the view is the picture's");
    Check(Near(top_right.x, 1) && Near(top_right.y, 1), "the top right of the view is the picture's");
    Check(Land(projection, {0, 0, -3}).x > 0.1f, "straight ahead is off centre in a lopsided view");
}

void DepthIsOneNearAndZeroFar() {
    const core::Mat4 projection = core::Project(kLopsided, 0.1f);
    Check(Near(Land(projection, {0, 0, -0.1f}).z, 1), "the near plane has depth 1");
    Check(Near(Land(projection, {0, 0, -0.2f}).z, 0.5f), "twice as far has half the depth");
    Check(Land(projection, {0, 0, -1e6f}).z < 1e-6f, "far away has depth 0");
}

void TheViewFollowsTheEye() {
    constexpr float kHalfSqrt2 = 0.70710678f;
    const core::Pose turned_left{{0, kHalfSqrt2, 0, kHalfSqrt2}, {1, 1.7f, 2}};
    const core::Vec4 ahead = core::ViewFrom(turned_left) * core::Vec4{-2, 1.7f, 2, 1};  // 3 m along -X
    Check(Near(ahead.x, 0) && Near(ahead.y, 0) && Near(ahead.z, -3), "after a left turn, -X is ahead");
    const core::Vec4 right = core::ViewFrom(turned_left) * core::Vec4{1, 1.7f, 1, 1};  // 1 m along -Z
    Check(Near(right.x, 1) && Near(right.z, 0), "after a left turn, -Z is to the right");
    const core::Pose lying_on_left_side{{0, 0, kHalfSqrt2, kHalfSqrt2}, {0, 0, 0}};  // rolled so that up is -X
    const core::Vec4 up = core::ViewFrom(lying_on_left_side) * core::Vec4{-1, 0, -2, 1};
    Check(Near(up.x, 0) && Near(up.y, 1) && Near(up.z, -2), "with the head rolled to the left, -X is up");
}

void PlacingPutsAndTurnsABox() {
    constexpr float kHalfSqrt2 = 0.70710678f;
    const core::Mat4 placed = core::Place({{0, kHalfSqrt2, 0, kHalfSqrt2}, {1, 2, 3}}, {4, 1, 2});
    const core::Vec4 side = placed * core::Vec4{0.5f, 0, 0, 1};  // the middle of its +X side, 2 m out, turned to -Z
    Check(Near(side.x, 1) && Near(side.y, 2) && Near(side.z, 1), "a box turns around its own centre");
}

void AnEyeSeesNearThingsShiftMore() {
    const auto shift = [](float distance) {
        const core::Mat4 projection = core::Project(kLopsided, 0.1f);
        const core::Mat4 left = projection * core::ViewFrom({{}, {-0.032f, 0, 0}});
        const core::Mat4 right = projection * core::ViewFrom({{}, {0.032f, 0, 0}});
        return Land(left, {0, 0, -distance}).x - Land(right, {0, 0, -distance}).x;
    };
    // The whole view is 2 tangents wide and 2 units in the picture, so the shift is the angle itself: 64 mm / distance.
    Check(Near(shift(1), 0.064f) && Near(shift(4), 0.016f), "the shift between the eyes is their distance over the depth");
}

}  // namespace

int main() {
    EdgesOfTheViewAreEdgesOfThePicture();
    DepthIsOneNearAndZeroFar();
    TheViewFollowsTheEye();
    PlacingPutsAndTurnsABox();
    AnEyeSeesNearThingsShiftMore();
    return failures == 0 ? 0 : 1;
}
