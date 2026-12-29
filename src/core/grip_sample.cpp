#include "core/grip_sample.h"

#include <cmath>

#include "core/head_sample.h"

namespace core {
namespace {

bool Unit(Quat q) {
    const float length = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    return length >= 0.99f && length <= 1.01f;
}

bool Finite(Vec3 value) { return std::isfinite(Length(value)); }

}  // namespace

void GripCenter::SetReference(const Pose& reference, std::uint64_t time, std::uint64_t epoch) {
    basis_ = Basis{reference.position, HeadForward(reference.orientation)};
    calibrated_ = true;
    InterruptTracking();
    last_ = time;
    epoch_ = epoch;
}

void GripCenter::InterruptTracking() {
    for (std::size_t hand = 0; hand < valid_.size(); ++hand) {
        if (valid_[hand]) ++losses_[hand];
        valid_[hand] = false;
    }
}

std::optional<Pose> GripCenter::Relative(const Pose& pose) const {
    if (!basis_ || !Unit(pose.orientation)) return {};
    const auto relative = pose.position - basis_->origin;
    const auto forward = basis_->forward;
    const Vec3 point{-forward.z * relative.x + forward.x * relative.z, relative.y,
                     -forward.x * relative.x - forward.z * relative.z};
    if (!Finite(point)) return {};
    // Undo the heading, a turn about Y that takes -Z to the neutral forward.
    const float half = 0.5f * std::atan2(-forward.x, -forward.z);
    return Pose{Multiply({0, -std::sin(half), 0, std::cos(half)}, pose.orientation), point};
}

GripSample GripCenter::Sample(std::uint64_t time, bool head_tracked, const EyePair& eyes, std::uint64_t epoch,
                              const std::array<std::optional<Pose>, 2>& world_grips, std::optional<Pose> world_aim_right) {
    GripSample result{time};
    const bool head_valid = head_tracked && Unit(eyes.left.orientation) && Unit(eyes.right.orientation) &&
                            Finite(eyes.left.position) && Finite(eyes.right.position);
    const bool changed = head_valid && (epoch != epoch_ || time < last_);
    const bool away = head_valid && time >= last_ && time - last_ >= kHeadsetAwayMs;
    if (changed || (away && !calibrated_)) {
        basis_.reset();
        calibrated_ = false;
    }
    if (!head_valid || changed || away) InterruptTracking();
    if (!head_valid) {
        result.losses = losses_;
        return result;
    }
    last_ = time;
    epoch_ = epoch;

    if (!basis_) {
        const auto orientation = HeadOrientation(eyes);
        if (orientation) basis_ = Basis{eyes.left.position * 0.5f + eyes.right.position * 0.5f, HeadForward(*orientation)};
    }

    for (std::size_t hand = 0; hand < world_grips.size(); ++hand) {
        if (world_grips[hand]) result.grips[hand] = Relative(*world_grips[hand]);
        if (valid_[hand] && !result.grips[hand]) ++losses_[hand];
        valid_[hand] = result.grips[hand].has_value();
    }
    if (result.grips[1] && world_aim_right) result.aim_right = Relative(*world_aim_right);
    result.losses = losses_;
    return result;
}

}  // namespace core
