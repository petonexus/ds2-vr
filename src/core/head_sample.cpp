#include "core/head_sample.h"

#include <cmath>

namespace core {
namespace {

float Dot(Quat a, Quat b) {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

Quat Scale(Quat q, float scale) {
    return {q.x * scale, q.y * scale, q.z * scale, q.w * scale};
}

bool Unit(Quat q) {
    const float squared = Dot(q, q);
    return std::isfinite(squared) && squared >= 0.99f && squared <= 1.01f;
}

bool Finite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

Quat Normalize(Quat q) { return Scale(q, 1.0f / std::sqrt(Dot(q, q))); }

Quat Heading(Quat q) {
    const auto forward = HeadForward(q);
    const float half = 0.5f * std::atan2(-forward.x, -forward.z);
    return {0, std::sin(half), 0, std::cos(half)};
}

}  // namespace

std::optional<Quat> HeadOrientation(const EyePair& eyes) {
    const auto left = eyes.left.orientation;
    auto right = eyes.right.orientation;
    if (!Unit(left) || !Unit(right)) return {};
    if (Dot(left, right) < 0) right = Scale(right, -1);
    return Normalize({left.x + right.x, left.y + right.y, left.z + right.z, left.w + right.w});
}

Vec3 HeadForward(Quat orientation) {
    auto forward = Rotate(orientation, {0, 0, -1});
    float horizontal = std::hypot(forward.x, forward.z);
    if (horizontal < 0.0001f) {
        const auto right = Rotate(orientation, {1, 0, 0});
        forward = {right.z, 0, -right.x};
        horizontal = std::hypot(forward.x, forward.z);
    }
    if (!(horizontal > 0)) return {0, 0, -1};
    return {forward.x / horizontal, 0, forward.z / horizontal};
}

std::optional<Pose> TrackedHeadReference(const EyePair& eyes) {
    const auto orientation = HeadOrientation(eyes);
    if (!orientation || !Finite(eyes.left.position) || !Finite(eyes.right.position)) return {};
    return Pose{Heading(*orientation), eyes.left.position * .5f + eyes.right.position * .5f};
}

void HeadCenter::SetReference(const Pose& reference, std::uint64_t time, std::uint64_t epoch) {
    neutral_ = reference;
    calibrated_ = true;
    last_ = time;
    epoch_ = epoch;
    ++centred_;
}

HeadSample HeadCenter::Sample(std::uint64_t time, bool tracked, const EyePair& eyes, std::uint64_t epoch) {
    const auto orientation = tracked ? HeadOrientation(eyes) : std::optional<Quat>{};
    if (!orientation || (send_position_ && (!Finite(eyes.left.position) || !Finite(eyes.right.position))))
        return {time, std::nullopt};

    Pose current{*orientation, {}};
    if (send_position_) current.position = eyes.left.position * 0.5f + eyes.right.position * 0.5f;
    if (!neutral_ || epoch != epoch_ || time < last_ || (!calibrated_ && time - last_ >= kHeadsetAwayMs)) {
        SetReference({Heading(current.orientation), current.position}, time, epoch);
        calibrated_ = false;
    }
    last_ = time;
    epoch_ = epoch;

    const auto inverse = Conjugate(neutral_->orientation);
    const auto relative = Normalize(Multiply(inverse, current.orientation));
    HeadSample sample{time, relative.w < 0 ? Scale(relative, -1) : relative};
    if (send_position_) {
        const auto position = Rotate(inverse, current.position - neutral_->position);
        if (!Finite(position)) {
            neutral_.reset();
            return {time, std::nullopt};
        }
        sample.position = position;
    }
    return sample;
}

}  // namespace core
