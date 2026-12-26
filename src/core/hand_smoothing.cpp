#include "core/hand_smoothing.h"

#include <cmath>

namespace core {
namespace {

float Alpha(float cutoff_hz, float dt) {
    if (!(cutoff_hz > 0.0f) || !(dt > 0.0f)) return 1.0f;
    const float tau = 1.0f / (6.2831853f * cutoff_hz);
    return 1.0f / (1.0f + tau / dt);
}

float Dot(Quat a, Quat b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
float Norm(Quat q) { return std::sqrt(Dot(q, q)); }
Quat Scale(Quat q, float s) { return {q.x * s, q.y * s, q.z * s, q.w * s}; }
Quat Add(Quat a, Quat b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
bool Finite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
bool Finite(Quat q) { return std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::isfinite(q.w); }

// From `a` toward `b` (in the same hemisphere, with `dot` between them) by the fraction t.
Quat Blend(Quat a, Quat b, float dot, float t) {
    if (dot > 0.9995f) return Add(a, Scale(Add(b, Scale(a, -1.0f)), t));  // nearly equal: a straight line will do
    const float theta = std::acos(dot);
    const float s = std::sin(theta);
    return Add(Scale(a, std::sin((1.0f - t) * theta) / s), Scale(b, std::sin(t * theta) / s));
}

}  // namespace

void HandSmoother::Reset() {
    primed_ = false;
    last_seconds_ = 0.0;
    smoothed_ = {};
    speed_ = 0.0f;
    rate_ = 0.0f;
}

bool HandSmoother::Step(double seconds, Pose* pose) {
    if (pose == nullptr || !Finite(pose->position) || !Finite(pose->orientation)) return false;
    const float length = Norm(pose->orientation);
    if (!(length > 1e-6f)) return false;
    Quat q = Scale(pose->orientation, 1.0f / length);

    const double step = seconds - last_seconds_;
    // A repeated time, or a short step back (a frame that matched an older sample), gives the last result again,
    // instead of starting over with a jump to the raw pose.
    if (primed_ && step <= 0.0 && step > -kHandSmoothingMaxGapSeconds) {
        *pose = smoothed_;
        return true;
    }
    if (!primed_ || !(step > 0.0) || step > kHandSmoothingMaxGapSeconds) {
        Reset();
        primed_ = true;
        last_seconds_ = seconds;
        smoothed_ = {q, pose->position};
        pose->orientation = q;
        return true;
    }

    const float dt = static_cast<float>(step);
    // Position: the speed sets the cutoff.
    const Vec3 delta = pose->position - smoothed_.position;
    speed_ += Alpha(settings_.position.d_cutoff_hz, dt) * (Length(delta) / dt - speed_);
    const float position_alpha = Alpha(settings_.position.min_cutoff_hz + settings_.position.beta * speed_, dt);
    smoothed_.position = smoothed_.position + delta * position_alpha;

    // Rotation: the turning rate sets the cutoff, and the new sample is taken from the same side of the sphere.
    float dot = Dot(smoothed_.orientation, q);
    if (dot < 0.0f) {
        q = Scale(q, -1.0f);
        dot = -dot;
    }
    if (dot > 1.0f) dot = 1.0f;
    rate_ += Alpha(settings_.rotation.d_cutoff_hz, dt) * (2.0f * std::acos(dot) / dt - rate_);
    const float rotation_alpha = Alpha(settings_.rotation.min_cutoff_hz + settings_.rotation.beta * rate_, dt);
    const Quat blended = Blend(smoothed_.orientation, q, dot, rotation_alpha);
    const float blended_length = Norm(blended);
    smoothed_.orientation = blended_length > 1e-6f ? Scale(blended, 1.0f / blended_length) : q;

    last_seconds_ = seconds;
    *pose = smoothed_;
    return true;
}

}  // namespace core
