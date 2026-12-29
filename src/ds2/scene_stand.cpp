#include "ds2/scene_stand.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace ds2 {
namespace {

// Two axes, or nothing: the part of `axis` along the ground.
std::optional<std::array<float, 2>> Heading(const std::array<float, 3>& axis, float sign = 1) {
    const float length = std::hypot(axis[0], axis[1]);
    if (!(length > .2f)) return {};
    return std::array{sign * axis[0] / length, sign * axis[1] / length};
}

float DegreesBetween(const std::array<float, 3>& a, const std::array<float, 3>& b) {  // both level
    return std::abs(std::atan2(a[0] * b[1] - a[1] * b[0], a[0] * b[0] + a[1] * b[1])) * 180 / std::numbers::pi_v<float>;
}

}  // namespace

decima::ViewFrustum Level(const decima::ViewFrustum& camera, const decima::ViewFrustum* before) {
    auto ahead = Heading(camera.axis_forward);
    if (!ahead && before) ahead = Heading(before->axis_forward);
    // Looking down, the top of the picture is what lies ahead. Looking up it is what lies behind.
    if (!ahead) ahead = Heading(camera.axis_up, camera.axis_forward[2] < 0 ? 1.f : -1.f);
    const auto [x, y] = ahead.value_or(std::array{0.f, 1.f});
    auto level = camera;
    level.axis_forward = {x, y, 0};
    level.axis_right = {y, -x, 0};
    level.axis_up = {0, 0, 1};
    return level;
}

bool SceneStand::Jumps(const decima::ViewFrustum& camera, std::uint64_t now) {
    const auto& at = camera.position;
    const double step = last_ ? std::hypot(at[0] - (*last_)[0], at[1] - (*last_)[1], at[2] - (*last_)[2]) : 0;
    last_ = at;
    if (!(std::exchange(step_, step) < kRests && step > kFar)) return false;
    const auto before = std::exchange(jumped_, now);
    return !before || now - *before >= kInMs;
}

void SceneStand::StandAt(const decima::ViewFrustum& camera, std::uint64_t now) {
    at_ = Level(camera, at_ ? &*at_ : nullptr);
    leaves_.reset();
    stood_ = now;
}

void SceneStand::CountPlace(std::uint64_t now) {
    std::ranges::rotate(places_, places_.begin() + 1);
    places_.back() = now;
}

SceneStand::Seen SceneStand::Follow(const decima::ViewFrustum& camera, bool cut, std::uint64_t now) {
    cut |= Jumps(camera, now);
    bool moved = !at_ || cut;
    if (screen_) {
        if (!cut || now - *screen_ < kScreenMs) return {.way = SceneWay::Window, .view = camera, .moved = cut};
        screen_.reset();
        places_ = {};
        StandAt(camera, now);
    } else if (moved) {
        StandAt(camera, now);
    } else {
        const auto here = Level(camera, &*at_);
        const double off = std::hypot(here.position[0] - at_->position[0], here.position[1] - at_->position[1], here.position[2] - at_->position[2]);
        if (!leaves_ && (off > kFar || DegreesBetween(at_->axis_forward, here.axis_forward) > kTurned)) leaves_ = now;
        if (leaves_ && now - *leaves_ >= kOutMs) {
            StandAt(camera, now);
            CountPlace(now);
            moved = true;
            if (Restless(now)) {
                screen_ = now;
                return {.way = SceneWay::Window, .view = camera, .moved = true};
            }
        }
    }
    // Its depths may change within a shot, and nothing else of the camera reaches the eyes.
    at_->near_plane = camera.near_plane;
    at_->far_plane = camera.far_plane;
    const auto part = [&](std::uint64_t since, std::uint64_t whole) { return std::min(1.f, static_cast<float>(now - since) / static_cast<float>(whole)); };
    return {.view = *at_, .light = std::min(part(stood_, kInMs), leaves_ ? 1 - part(*leaves_, kOutMs) : 1), .moved = moved};
}

float SceneSubject::Follow(float focus, bool cut, std::uint64_t now) {
    constexpr float kSlowMs = 400;
    if (cut || !last_) at_ = focus;
    else at_ += (focus - at_) * -std::expm1(-static_cast<float>(now - last_) / kSlowMs);
    last_ = now;
    return at_;
}

}  // namespace ds2
