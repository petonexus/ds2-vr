#include "core/stance.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace core {
namespace {

constexpr float kLean = 0.1f;      // a head this far from the body leans, and does not need another place for the body
constexpr float kReturn = 0.3f;    // metres a second, while the player walks
constexpr float kWalking = 0.25f;  // of the left stick

// The neck, which the head turns around and the body stands under.
Vec3 Neck(const Pose& head) {
    const auto ahead = Rotate(head.orientation, {0, 0, -1}), top = Rotate(head.orientation, {0, 1, 0});
    const auto level = ahead + top * -ahead.y;
    const float length = std::hypot(level.x, level.z);
    const float back = length > 0.0001f ? Stance::kEyeSetback / length : 0;
    return {head.position.x - level.x * back, 0, head.position.z - level.z * back};
}

Vec3 About(Vec3 v, float degrees_to_the_right) {
    const float half = -0.5f * degrees_to_the_right * std::numbers::pi_v<float> / 180;
    return Rotate({0, std::sin(half), 0, std::cos(half)}, v);
}

}  // namespace

Pose Stance::Place(const Pose& tracked) const {
    return {tracked.orientation, tracked.position - body_.value_or(Vec3{0, 0, kEyeSetback})};
}

Pose Stance::OverTheBody(const Pose& tracked) const {
    auto placed = Place(tracked);
    placed.position.z += kEyeSetback;  // level, along the body's back, however the head looks
    return placed;
}

void Stance::SetTurn(int degrees, float rate) {
    snap_.degrees = ClampSnapTurnDegrees(degrees);
    const auto bounded = std::isfinite(rate) ? std::clamp(rate, 0.f, 180.f) : 0.f;
    if (rate_ != bounded) InterruptTurn();
    rate_ = bounded;
}

float Stance::Step(float turn, float seconds, bool allowed) {
    if (!allowed || !std::isfinite(turn)) {
        InterruptTurn();
        return 0;
    }
    if (!rate_) return static_cast<float>(UpdateSnapTurn(turns_, snap_, turn, true).applied_degrees);
    if (!(seconds >= 0 && seconds <= .1f)) {
        InterruptTurn();
        return 0;
    }
    const float travel = std::min(std::abs(turn), 1.f);
    if (travel <= snap_.release) {
        turns_.armed = true;
        return 0;
    }
    if (!turns_.armed) return 0;
    const float speed = rate_ * ((travel - snap_.release) / (1 - snap_.release));
    return std::copysign(speed * seconds, turn);
}

void Stance::Update(const std::optional<Pose>& head, float turn, float walk, float seconds, bool can_turn) {
    const float step = Step(turn, seconds, head && can_turn);
    if (!head) return;
    const auto neck = Neck(*head);
    if (!body_) body_ = neck;
    // The body turns around the neck, so the neck keeps its place in the world.
    if (step != 0) {
        heading_ += step;
        if (heading_ > 180) heading_ -= 360;
        if (heading_ <= -180) heading_ += 360;
        body_ = neck - About(neck - *body_, -step);
    }

    const auto off = neck - *body_;
    const float distance = Length(off);
    if (walk > kWalking && distance > kLean && seconds > 0 && std::isfinite(seconds)) {
        body_ = *body_ + off * (std::min(kReturn * seconds, distance - kLean) / distance);
    }
}

}  // namespace core
