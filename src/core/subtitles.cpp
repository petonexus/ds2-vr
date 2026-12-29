#include "core/subtitles.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "core/screen.h"

namespace core {
namespace {

constexpr float kDegree = std::numbers::pi_v<float> / 180;

}  // namespace

PixelRect SubtitleRect(std::uint32_t width, std::uint32_t height) {
    if (width < 64 || height < 64) return {};
    const auto wide = std::min(width, height * 6 / 5);
    return {(width - wide) / 2, height * 81 / 100, wide, height * 18 / 100};  // the speaker's name and two lines
}

float Appear::Follow(bool shown, std::uint64_t now) {
    const auto passed = last_ ? std::min(now - last_, Fade::kHalfMs) : 0;
    last_ = now;
    light_ = shown ? std::min(light_ + passed, Fade::kHalfMs) : light_ - std::min(light_, passed);
    return static_cast<float>(light_) / Fade::kHalfMs;
}

void SubtitlePlace::Restart() {
    heading_.reset();
    turning_ = false;
    last_ = 0;
}

Pose SubtitlePlace::Follow(const EyePair& eyes, std::uint64_t now) {
    const auto head = HeadFromEyes(eyes);
    const auto ahead = Rotate(head.orientation, {0, 0, -1}), top = Rotate(head.orientation, {0, 1, 0});
    const auto level = ahead + top * -ahead.y;  // straight down it is where the top of the head points
    const float looking = std::atan2(-level.x, -level.z);
    const float seconds = last_ ? std::min(now - last_, std::uint64_t{100}) / 1000.0f : 0;
    last_ = now;
    if (!heading_) heading_ = looking;
    const float off = std::remainder(looking - *heading_, 2 * std::numbers::pi_v<float>);
    turning_ = std::abs(off) > (turning_ ? kDegree : kSlack * kDegree);
    if (turning_) *heading_ += off * (1 - std::exp(-seconds / kSeconds));

    const Vec3 forward{-std::sin(*heading_), 0, -std::cos(*heading_)};
    const auto position = head.position + forward * (distance_ * std::cos(below_ * kDegree)) +
                          Vec3{0, -distance_ * std::sin(below_ * kDegree), 0};
    const auto back = head.position - position, z = back * (1 / Length(back));
    const auto x = Cross(Vec3{0, 1, 0}, z) * (1 / Length(Cross(Vec3{0, 1, 0}, z)));
    return {FromAxes(x, Cross(z, x), z), position};
}

}  // namespace core
