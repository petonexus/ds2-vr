#include "core/body.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "core/arm_ik.h"
#include "core/head_anchor.h"

namespace core {
namespace {

constexpr Vec3 kForward{0, 0, -1};
constexpr Vec3 kUp{0, 1, 0};
constexpr float kStickDeadZone = 0.2f;
constexpr float kWalkMetresPerSecond = 1.4f;
constexpr double kMovementMaxGap = 0.2;

Quat Yaw(float radians) {
    const float half = radians * 0.5f;
    return {0, std::sin(half), 0, std::cos(half)};
}

Vec3 MoveOnPlane(Vec3 forward, float x, float y, float metres) {
    if (!std::isfinite(x) || !std::isfinite(y)) return {};
    x = std::clamp(x, -1.0f, 1.0f);
    y = std::clamp(y, -1.0f, 1.0f);
    const float magnitude = std::hypot(x, y);
    if (magnitude <= kStickDeadZone) return {};
    const float speed = (std::min(magnitude, 1.0f) - kStickDeadZone) / (1.0f - kStickDeadZone);
    const Vec3 right = Cross(forward, kUp);
    return (right * x + forward * y) * (metres * speed / magnitude);
}

std::optional<BodyArm> SolveArm(const Pose& torso, const Pose& grip, float side) {
    const auto place = [&](Vec3 offset) { return torso.position + Rotate(torso.orientation, offset); };
    ArmIkInput arm;
    arm.shoulder = place({side * 0.19f, 0.18f, 0});
    arm.elbow = place({side * 0.25f, -0.08f, -0.08f});
    arm.wrist = place({side * 0.27f, -0.22f, -0.29f});
    arm.pole = place({side * 0.48f, -0.35f, 0.12f});
    arm.target_wrist = grip.position;
    const ArmIkResult solved = SolveArmIk(arm);
    if (solved.status == ArmIkStatus::Degenerate) return std::nullopt;
    return BodyArm{arm.shoulder, solved.solved_elbow, {grip.orientation, solved.solved_wrist}};
}

}  // namespace

BodyPose Body::Update(double seconds, const Pose& tracking_head, const BodyInput& input) {
    const bool active = input.focused && std::isfinite(seconds);
    const double elapsed = previous_seconds_ ? seconds - *previous_seconds_ : 0.0;
    if (!active) previous_seconds_.reset();
    else if (!previous_seconds_ || elapsed > 0.0 || elapsed <= -kMovementMaxGap) previous_seconds_ = seconds;

    const Vec3 look = Rotate(tracking_head.orientation, kForward);
    const Vec3 flat{look.x, 0, look.z};
    const float length = Length(flat);
    if (length > 0.01f) tracking_forward_ = flat * (1.0f / length);

    const auto turn = UpdateSnapTurn(turn_, {}, input.turn_x, active && input.turn_active);
    if (turn.fired) {
        const Vec3 pivot = TransformPose(world_from_tracking_, tracking_head).position;
        constexpr float kRadians = std::numbers::pi_v<float> / 180.0f;
        world_from_tracking_.orientation = Yaw(-static_cast<float>(turn.total_degrees) * kRadians);
        world_from_tracking_.position = pivot - Rotate(world_from_tracking_.orientation, tracking_head.position);
    }

    const Vec3 forward = Rotate(world_from_tracking_.orientation, tracking_forward_);
    if (active && input.move_active && elapsed > 0.0 && elapsed <= kMovementMaxGap) {
        world_from_tracking_.position = world_from_tracking_.position +
            MoveOnPlane(forward, input.move_x, input.move_y, kWalkMetresPerSecond * static_cast<float>(elapsed));
    }

    BodyPose pose;
    pose.world_from_tracking = world_from_tracking_;
    pose.torso.orientation = Yaw(std::atan2(-forward.x, -forward.z));
    pose.torso.position = TransformPose(world_from_tracking_, tracking_head).position +
        Rotate(pose.torso.orientation, {0, -0.39f, 0.10f});

    for (std::size_t hand = 0; hand < hands_.size(); ++hand) {
        auto grip = input.grips[hand];
        // Smooth in physical tracking space so walking and snap turns affect the eyes and both hands on the same frame.
        if (active && grip && hands_[hand].Step(seconds, &*grip)) {
            pose.arms[hand] = SolveArm(pose.torso, TransformPose(world_from_tracking_, *grip), hand == 0 ? -1.0f : 1.0f);
        } else {
            hands_[hand].Reset();
        }
    }
    return pose;
}

}  // namespace core
