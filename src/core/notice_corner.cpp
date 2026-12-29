#include "core/notice_corner.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace core {
namespace {

// In shares of the interface's height: from its top, and from its left edge.
// Below the band, from .69 down, stands the first of three prompts beside cargo: with .28 its button was in here too (S002/005).
constexpr float kTop = .42f, kBand = .265f, kWide = .82f;
constexpr float kMiddleAcross = .25f, kMiddleDown = .55f;  // of a common notice, whose place in the corner is the one below

}  // namespace

PixelRect NoticeRect(std::uint32_t width, std::uint32_t height) {
    if (width < 64 || height < 64) return {};
    const auto share = [&](float of) { return static_cast<std::uint32_t>(height * of); };
    return {0, share(kTop), std::min(share(kWide), width / 2), share(kBand)};
}

std::optional<NoticeCorner::Shown> NoticeCorner::Follow(const EyePair& eyes, std::uint64_t now, bool up, std::uint64_t picture,
                                                        const PixelRect& box, std::uint32_t band_height) {
    if (!up) old_ = std::max(old_, picture);
    const bool shown = up && picture > old_ && box.width && box.height && band_height;
    if (shown) box_ = box;
    const float light = light_.Follow(shown, now);
    if (!(light > 0) || !box_.width || !band_height) {
        place_.Restart();
        box_ = {};
        return {};
    }
    const auto at = place_.Follow(eyes, now);
    const auto head = HeadFromEyes(eyes).position;
    constexpr float half = kLeft * std::numbers::pi_v<float> / 360;
    const Quat aside{0, std::sin(half), 0, std::cos(half)};
    const auto turned = Multiply(aside, at.orientation);
    // One that is longer or higher than the common one grows from where the game has it, so the words do not walk about.
    const float metre = kTall * kBand / static_cast<float>(band_height);
    const float across = (box_.left + box_.width / 2.f) * metre - kMiddleAcross * kTall;
    const float down = (box_.top + box_.height / 2.f) * metre - (kMiddleDown - kTop) * kTall;
    const auto middle = head + Rotate(aside, at.position - head);
    return Shown{{{turned, middle + Rotate(turned, {across, -down, 0})}, box_.width * metre, box_.height * metre}, box_, light};
}

}  // namespace core
