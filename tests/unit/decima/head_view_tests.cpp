#include "decima/head_view.h"

#include <cmath>
#include <cstdio>
#include <limits>

namespace {
int failures = 0;
void Check(bool ok, const char* text) {
    if (ok) return;
    std::printf("FAIL: %s\n", text);
    ++failures;
}
using Axis = std::array<float, 3>;
bool Near(Axis a, Axis b) {
    for (int i = 0; i < 3; ++i) if (std::abs(a[i] - b[i]) > 0.00001f) return false;
    return true;
}
}  // namespace

int main() {
    // Measured in run S080. This camera looks down and across the horizontal axes.
    const decima::ViewFrustum native{{947.5650024414062, -3947.357666015625, 118.02448272705078},
        {0.44472337f, 0.89566797f, 0}, {-0.7849221f, 0.38973507f, -0.48166755f},
        {-0.43141416f, 0.21420884f, 0.8763539f}, 0.2f, 10000, 0.08326f, -0.08326f, -0.1989f, 0.1989f, 0};
    Check(decima::TransformView(native, {}) == native, "recentered tracking leaves all fields unchanged");
    constexpr float s = 0.70710678f;
    const auto yaw = decima::TransformView(native, {{0, -s, 0, s}, {0, 0, -0.25f}});
    Check(yaw && Near(yaw->axis_forward, native.axis_right) && Near(yaw->axis_up, native.axis_up),
          "right yaw follows the player's tilted right axis");
    Check(yaw && std::abs(yaw->position[2] - (native.position[2] - 0.25 * 0.48166755)) < 1e-7,
          "forward room motion follows the native basis before head rotation");
    const auto pitch = decima::TransformView(native, {{s, 0, 0, s}, {0, 0.12f, 0}});
    Check(pitch && Near(pitch->axis_forward, native.axis_up) && Near(pitch->axis_right, native.axis_right),
          "pitch up follows native up");
    const auto roll = decima::TransformView(native, {{0, 0, s, s}, {}});
    Check(roll && Near(roll->axis_right, native.axis_up) && Near(roll->axis_forward, native.axis_forward),
          "roll leaves the forward ray fixed");
    const auto left = decima::TransformView(native, {{}, {-0.032f, 0, 0}});
    const auto right = decima::TransformView(native, {{}, {0.032f, 0, 0}});
    Check(left && right && std::abs(right->position[1] - left->position[1] - 0.064 * 0.89566797) < 1e-7,
          "millimetre eye offsets survive far from the world origin");
    Check(left && left->near_plane == native.near_plane && left->far_plane == native.far_plane &&
          left->left == native.left && left->right == native.right && left->top == native.top &&
          left->bottom == native.bottom && left->projection_mode == native.projection_mode,
          "the transform preserves projection");
    Check(!decima::TransformView(native, {{0, 0, 0, 0}, {}}), "reject invalid orientation");
    Check(!decima::TransformView(native, {{}, {0, std::numeric_limits<float>::infinity(), 0}}),
          "reject non-finite translation");
    auto bad = native;
    bad.axis_forward = bad.axis_up;
    Check(!decima::TransformView(bad, {}), "reject collapsed view basis");
    bad = native;
    for (float& x : bad.axis_right) x = -x;
    Check(!decima::TransformView(bad, {}), "reject reflected basis");
    bad = native;
    bad.position[0] = std::numeric_limits<double>::quiet_NaN();
    Check(!decima::TransformView(bad, {}), "reject invalid native position");
    return failures ? 1 : 0;
}
