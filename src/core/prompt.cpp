#include "core/prompt.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace core {
namespace {

constexpr float kDegree = std::numbers::pi_v<float> / 180;

}  // namespace

PixelRect PromptRect(std::uint32_t width, std::uint32_t height) {
    if (width < 64 || height < 64) return {};
    return {width * 36 / 100, height * 65 / 100, width * 48 / 100, height * 16 / 100};
}

PromptView::Size PromptView::Of(const PixelRect& box, float interface_height) {
    if (!box.width || !box.height || !(interface_height > 0)) return {};
    const float pixel = std::min({kTall / (kLetters * interface_height), kWidest / box.width, kTallest / box.height});
    return {box.width * pixel, box.height * pixel};
}

float PromptView::Clear(float height) {
    constexpr float kBand = SubtitlePlace::kWidth * kSubtitleBand / 1.2f;  // SubtitleRect is 120% of the height wide
    const auto half = [](float metres) { return std::atan(metres / 2 / SubtitlePlace::kDistance) / kDegree; };
    return half(kBand) + kGap + half(height);
}

std::optional<Pose> PromptView::Follow(const EyePair& eyes, std::uint64_t now, bool offered, float distance, float below,
                                       float height, bool speech) {
    if (!offered) {
        place_.Restart();
        away_.reset();
        under_ = false;
        return {};
    }
    // Keep the usual subtitle-relative anchor for small glances. A console close to the player can be
    // far below the horizon. Let the prompt enter the lower view without moving the dialogue with it.
    const auto head = HeadFromEyes(eyes);
    const auto forward = Rotate(head.orientation, {0, 0, -1});
    const float down = std::asin(std::clamp(-forward.y, -1.f, 1.f)) / kDegree;
    float angle = std::clamp(Below(below, height), down - 12, down + 12);
    under_ = speech && down > below + (under_ ? 4 : 10);
    if (speech) angle = under_ ? std::max(angle, below + Clear(height)) : std::min(angle, below - Clear(height));
    place_.Set(distance, angle);
    auto pose = place_.Follow(eyes, now);
    // Retain the reading slack for a quick glance. Reacquire after a large, sustained turn.
    if (Dot(pose.position - head.position, forward) >= .85f * distance) away_.reset();
    else if (!away_ || now < *away_) away_ = now;
    else if (now - *away_ >= 100) {
        place_.Restart();
        pose = place_.Follow(eyes, now);
        away_.reset();
    }
    return pose;
}

}  // namespace core
