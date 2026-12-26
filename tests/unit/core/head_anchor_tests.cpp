#include "core/head_anchor.h"

#include <cmath>
#include <cstdio>

namespace {

constexpr float kHalfSqrt2 = 0.70710678f;
constexpr core::Vec3 kForward{0, 0, -1};
constexpr core::Vec3 kUp{0, 1, 0};
constexpr core::Quat kTurnLeft{0, kHalfSqrt2, 0, kHalfSqrt2};
constexpr core::Quat kTurnRight{0, -kHalfSqrt2, 0, kHalfSqrt2};

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

bool Near(core::Vec3 a, core::Vec3 b) { return core::Length(a - b) < 1e-4f; }

void AlignsNeutralHeadWithPlayerAnchor() {
    const core::Pose tracked_neutral{kTurnRight, {4, 1, 5}};
    const core::Pose anchor{kTurnLeft, {12, 2, -4}};

    const core::Pose world = core::TrackingToWorld(anchor, tracked_neutral);
    const core::Pose head = core::TransformPose(world, tracked_neutral);
    Check(Near(head.position, anchor.position), "the neutral tracking position lands at the player anchor");
    Check(Near(core::Rotate(head.orientation, kForward), {-1, 0, 0}), "the neutral view faces the player's direction");
    Check(Near(core::Rotate(head.orientation, kUp), kUp), "neutral retains the anchor's up direction");
}

void TrackingCanMoveAndTurnRelativeToThePlayer() {
    const core::Pose tracked_neutral{{}, {1, 1.6f, 2}};
    const core::Pose anchor{kTurnLeft, {4, 2, -3}};
    const core::Pose tracked_head{{kHalfSqrt2, 0, 0, kHalfSqrt2}, {1.3f, 1.45f, 1.5f}};

    const core::Pose head = core::TransformPose(core::TrackingToWorld(anchor, tracked_neutral), tracked_head);
    Check(Near(head.position, {3.5f, 1.85f, -3.3f}), "translation follows the player's forward and right axes");
    Check(Near(core::Rotate(head.orientation, kForward), kUp), "the head can look up independently of the player");
    Check(Near(core::Rotate(head.orientation, kUp), {1, 0, 0}), "the player yaw composes after the head pitch");
}

void KeepsBothEyesDistinct() {
    const core::Pose world{kTurnLeft, {4, 2, -3}};
    const core::EyePair tracked{{kTurnRight, {-0.032f, 0, 0}}, {kTurnLeft, {0.032f, 0, 0}}};
    const core::EyePair eyes = core::TransformEyes(world, tracked);

    Check(Near(eyes.left.position, {4, 2, -2.968f}), "the left eye retains its place beside the head");
    Check(Near(eyes.right.position, {4, 2, -3.032f}), "the right eye retains its place beside the head");
    Check(std::fabs(core::EyeSeparation(eyes) - 0.064f) < 1e-4f, "anchoring keeps physical eye separation");
    Check(Near(core::Rotate(eyes.left.orientation, kForward), kForward), "the left eye keeps its own orientation");
    Check(Near(core::Rotate(eyes.right.orientation, kForward), {0, 0, 1}), "the right eye keeps its own orientation");
}

}  // namespace

int main() {
    AlignsNeutralHeadWithPlayerAnchor();
    TrackingCanMoveAndTurnRelativeToThePlayer();
    KeepsBothEyesDistinct();
    return failures == 0 ? 0 : 1;
}
