// Tells a quick look from a cut. Both turn the camera far from one pair to the next, but only a look turns the head as far.
#pragma once

#include <cmath>
#include <optional>

#include "core/even_turn.h"
#include "core/pose.h"
#include "render/frame_warp.h"

namespace ds2 {

// Degrees that the camera turned from the pair before without the head: by a stick, a snap turn or a cut. 0 when the cameras are not
// known. `eye` holds both ways, and its motion is `width` by `height` texels. A roll does not count.
inline float TurnedAlone(const render::WarpEye& eye, unsigned width, unsigned height) {
    const auto& now = eye.drawn;
    const auto& before = eye.drawn_before;
    const float x = static_cast<float>(width) * -now[0] / (now[1] - now[0]), y = static_cast<float>(height) * now[3] / (now[3] - now[2]);
    const auto row = [&](std::size_t i) { return eye.camera[i * 4] * x + eye.camera[i * 4 + 1] * y + eye.camera[i * 4 + 2]; };
    const float depth = row(2);
    // Straight ahead now, seen from the eye of the pair before: as the game's cameras stood, and as the head did.
    const core::Vec3 camera{before[0] * depth + (before[1] - before[0]) * row(0) / static_cast<float>(width),
                            before[3] * depth - (before[3] - before[2]) * row(1) / static_cast<float>(height), -depth};
    const core::Vec3 head{-eye.to_before[2], -eye.to_before[6], -eye.to_before[10]};
    return std::atan2(core::Length(core::Cross(camera, head)), core::Dot(camera, head)) * 57.29578f;
}

// The limit that DLSS has for the whole turn (decima::sky::kOneScene). A snap of 45 degrees is past it, one of 15 is not.
constexpr float kCutDegrees = 20;
// More than the smooth turn does in a pair: a snap, which is over with that pair. Nothing goes on past it.
constexpr float kSnapDegrees = 10;

// Where the stick has turned the player to in the picture made at `part` between two pairs, in degrees, for a window that puts pictures
// where the world is. None in one that turns by snaps.
inline std::optional<float> HeadingBetween(std::optional<float> before, std::optional<float> newest, float part) {
    if (!before || !newest) return newest;
    return *newest + std::remainder(*before - *newest, 360.f) * (1 - part);
}

// That heading with the refresh that the stick had turned him to it for. `before` is empty for a picture that is no made one.
inline core::EvenTurn::Moment MomentBetween(std::optional<core::EvenTurn::Moment> before, core::EvenTurn::Moment newest, float part) {
    if (!before) return newest;
    const auto back = static_cast<std::int64_t>(static_cast<double>(newest.display - before->display) * (1. - part));
    return {newest.display - back, *HeadingBetween(before->heading, newest.heading, part)};
}

}  // namespace ds2
