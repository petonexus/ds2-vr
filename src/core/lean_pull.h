// The side that the load pulls the player to when he loses his balance, felt in the hand of that side before he falls: weak at
// first, then stronger and stronger, and nothing in the other hand.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/panel_place.h"
#include "core/rumble.h"

namespace core {

class LeanPull {
public:
    // Parts of the lean at which he falls. From half on the game itself counts him as no longer standing well: it refuses his blows.
    // Its own warning comes at .75, and at .3 its straps begin to have an effect.
    static constexpr float kFrom = .5f, kUntil = .4f;
    static constexpr std::uint64_t kKeepMs = 250;  // the game's word is read ten times a second, and one can be missing

    // Once a frame, with the lean of the last reply: positive to the right, and nothing when the reply has none.
    void Follow(std::uint64_t now, std::optional<float> lean) {
        if (now < at_) *this = {};
        if (!lean) {
            if (now - at_ > kKeepMs) lean_ = 0;
            return;
        }
        at_ = now;
        const bool same = (*lean > 0) == (lean_ > 0);
        lean_ = std::abs(*lean) >= (lean_ != 0 && same ? kUntil : kFrom) ? *lean : 0;
    }
    bool Fresh(std::uint64_t now) const { return now >= at_ && now - at_ <= 2 * kKeepMs; }  // on a ladder or a line nobody asks
    std::optional<std::size_t> side() const { return lean_ != 0 ? std::optional<std::size_t>(lean_ > 0 ? 1 : 0) : std::nullopt; }
    // 0 where it lets go, 1 where he falls.
    float strength() const { return lean_ != 0 ? std::clamp((std::abs(lean_) - kUntil) / (1 - kUntil), 0.f, 1.f) : 0; }

    // The game's own vibration with this over it. The other hand is still meanwhile: his steps shake both, and would hide the side.
    Motors Over(Motors game) const {
        const auto pulled = side();
        if (!pulled) return game;
        const float felt = MotorFor(kFaint + (kFull - kFaint) * strength());
        return *pulled ? Motors{0, std::max(game.right, felt)} : Motors{std::max(game.left, felt), 0};
    }

private:
    static constexpr float kFaint = .10f, kFull = .90f;  // as a controller takes them
    float lean_ = 0;
    std::uint64_t at_ = 0;
};

// The light on that side of the view, for a player who turned it on: upright, beside what he looks at, and it goes with the head.
inline constexpr float kLeanLightAway = 1.6f, kLeanLightOut = 24, kLeanLightBelow = 4;  // metres, and degrees from the middle of the view
inline constexpr float kLeanLightWidth = .22f, kLeanLightHeight = .66f;
inline PanelPlane LeanLight(const Pose& head, std::size_t side) {
    constexpr float kRadians = 3.14159265f / 180;
    const float out = kLeanLightOut * kRadians * (side ? 1.f : -1.f), below = kLeanLightBelow * kRadians;
    const Vec3 way{std::sin(out) * std::cos(below), -std::sin(below), -std::cos(out) * std::cos(below)};
    const Quat faces{0, std::sin(-out / 2), 0, std::cos(-out / 2)};
    return {{Multiply(head.orientation, faces), head.position + Rotate(head.orientation, way * kLeanLightAway)}, kLeanLightWidth, kLeanLightHeight};
}

}  // namespace core
