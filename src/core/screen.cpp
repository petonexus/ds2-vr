#include "core/screen.h"

#include "core/binocular_fit.h"

#include <algorithm>
#include <cmath>

namespace core {

Pose ScreenBefore(const EyePair& eyes, float distance) {
    const auto head = HeadFromEyes(eyes);
    const auto ahead = Rotate(head.orientation, {0, 0, -1}), top = Rotate(head.orientation, {0, 1, 0});
    const auto level = ahead + top * -ahead.y;  // straight down it is where the top of the head points
    const float length = std::hypot(level.x, level.z);
    const Vec3 forward = length > 0.0001f ? Vec3{level.x / length, 0, level.z / length} : Vec3{0, 0, -1};
    const float half = 0.5f * std::atan2(-forward.x, -forward.z);
    return {{0, std::sin(half), 0, std::cos(half)}, head.position + forward * distance};
}

PanelPlane ChoiceScreen(const EyePair& eyes, const std::array<Frustum, 2>& fields, float aspect) {
    const auto gaze = Between(eyes.left.orientation, eyes.right.orientation, .5f);
    const Vec3 back = Rotate(gaze, {0, 0, 1}), across = Cross({0, 1, 0}, back);
    // Follow heading and pitch at opening, without setting the text at a slant if the player tilted their head.
    const float level = Length(across);
    const Vec3 right = level > .01f ? across * (1 / level) : Rotate(gaze, {1, 0, 0}), up = Cross(back, right);
    const auto centre = HeadFromEyes(eyes).position - back * kScreenAway;
    const float width = ScreenWidth(aspect), height = width / aspect;
    const auto scale = BinocularFit(eyes, fields, centre, right * (.5f * width), up * (.5f * height));
    return {{FromAxes(right, up, back), centre}, width * scale, height * scale};
}

Pose HeadBefore(const Pose& screen, float distance, const Pose& head) {
    const auto back = Conjugate(screen.orientation);
    return {Multiply(back, head.orientation), Rotate(back, head.position - screen.position) + Vec3{0, 0, -distance}};
}

bool NearbyBoardViews(const PictureHead::BoardView& screen, const PictureHead::BoardView& pair) {
    const auto aligned = [](Vec3 a, Vec3 b) {
        constexpr float kCosTwelveDegrees = .9781476f;
        return Dot(a, b) > kCosTwelveDegrees * Length(a) * Length(b);
    };
    const auto& [sx, sy, sz] = screen.position;
    const auto& [px, py, pz] = pair.position;
    return screen.exit && screen.exit == pair.exit && !screen.stereo && pair.stereo &&
           std::hypot(sx - px, sy - py, sz - pz) <= 0.75 && aligned(screen.forward, pair.forward) && aligned(screen.up, pair.up);
}

bool BoardPresentation::Submit(const PictureHead& head, bool flat, float exposure, std::uint64_t now, std::uint64_t tracked_lease) {
    const auto id = head.board.exit;
    if (!id || id < exit || id > now || flat == head.board.stereo || !(exposure >= 0 && exposure <= 1) ||
        (!flat && (!head.serial || !tracked_lease || head.pose_lease != tracked_lease))) return false;
    if (exit != id) *this = BoardPresentation{id};
    if (stereo || (flat && screen) || now < screen) return false;
    if (flat) screen = now;
    else {
        stereo = now;
        light = exposure;
    }
    return true;
}

Fade::Shown Fade::Follow(bool flat, std::uint64_t now, bool confirmed_return) {
    const auto passed = std::min(now - last_, kHalfMs);
    last_ = now;
    const auto crossing = confirmed_return && !flat && flat_ == true ? kHalfMs / 2 : 0;
    // After a stall at the switch, keep one intermediate exposure instead of flashing straight to full.
    if (flat_ == flat) light_ = std::min(light_ + std::min(passed, kHalfMs / 2), kHalfMs);
    else light_ -= std::min(light_ - std::min(light_, crossing), passed);
    const bool changed = flat_ != flat && light_ <= crossing;
    if (changed) flat_ = flat;
    return {*flat_, static_cast<float>(light_) / kHalfMs, changed};
}

}  // namespace core
