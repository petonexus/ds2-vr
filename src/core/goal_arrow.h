// The way to the goal beside its words on the watch: an arrow as on a map that lies before him, and how far it is.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <numbers>
#include <optional>
#include <string>

#include "core/pose.h"
#include "core/ui_language.h"

namespace core {

struct GoalArrow {
    static constexpr int kSteps = 72;  // of a whole turn, so that a head that trembles draws nothing anew
    bool shown = false;
    bool here = false;           // inside the area of the goal: no arrow and no distance
    std::optional<int> step;     // clockwise from the top of the screen; none when he stands almost over it
    std::uint32_t metres = 0;    // rounded as it is written
    bool operator==(const GoalArrow&) const = default;
};

// The way `to` (level, in the room) on a screen that stands before the player: radians clockwise from its top. The top of the screen
// means ahead along the floor, as on a map held level, and its right is his right. It is measured from where the screen itself looks,
// for the screen follows the head late: the arrow is then right for the place at which he sees it. The forearm has no say.
inline std::optional<float> GoalTurn(const Pose& screen, Vec3 to) {
    const Vec3 ahead = Rotate(screen.orientation, {0, 0, -1});  // the front of a panel looks along +Z, at him
    if (!(std::hypot(ahead.x, ahead.z) > .1f) || !(std::hypot(to.x, to.z) >= 1)) return {};
    return std::atan2(to.z * ahead.x - to.x * ahead.z, to.x * ahead.x + to.z * ahead.z);
}

// Single metres near by, tens from a hundred, and tenths of a kilometre from one.
inline std::uint32_t GoalRounded(float metres) {
    const float unit = metres < 100 ? 1.f : metres < 995 ? 10.f : 100.f;
    return static_cast<std::uint32_t>(std::lround(metres / unit) * static_cast<long>(unit));
}

inline std::string GoalDistance(std::uint32_t metres, UiLanguage language) {
    if (metres < 1000) return std::to_string(metres) + " m";
    return std::to_string(metres / 1000) + UiText(language, ".", ",") + std::to_string(metres % 1000 / 100) + " km";
}

// `metres` is the whole way and `radius` that of the goal's area, or zero. `before` is what the screen showed last.
inline GoalArrow ArrowTo(const Pose& screen, Vec3 to, float metres, float radius, const GoalArrow& before) {
    if (!(metres >= 0) || !(metres < 100'000)) return {};
    if (radius > 0 && metres <= radius) return {true, true};
    GoalArrow arrow{true, false, {}, GoalRounded(metres)};
    const auto turn = GoalTurn(screen, to);
    if (!turn) return arrow;
    constexpr int kSteps = GoalArrow::kSteps;
    const float at = *turn * kSteps / (2 * std::numbers::pi_v<float>);
    arrow.step = (static_cast<int>(std::lround(at)) + kSteps) % kSteps;
    if (before.step) {  // it stays until the way is well past the middle between two steps
        const float off = std::remainder(at - static_cast<float>(*before.step), static_cast<float>(kSteps));
        if (std::abs(off) < .8f) arrow.step = before.step;
    }
    return arrow;
}

}  // namespace core
