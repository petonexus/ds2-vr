// A finger on the watch while the flat screen is up: it presses View, which the controllers do not have. On the map that is the filter
// of the icons, in the menus the information, in a scene the like. In the world the same touch asks for the game's menu (body_moves.cpp).
#pragma once

#include <cstdint>
#include <optional>
#include <utility>

#include "core/hand_signs.h"
#include "core/rumble.h"
#include "core/wheel_action.h"

namespace core {

class ScreenTouch {
public:
    // What the wheel's call for help takes. If the trial viewpages finds that a page wants a hold, this becomes 600, and nothing else.
    static constexpr std::uint16_t kViewMs = 120;

    // Once per frame, the buttons to hold. `up`: the flat screen stands there and the player is not in the world. While it is not, the
    // finger has to leave the watch again first, so a touch from the world is none here. `quiet`: his hands do nothing else.
    std::uint16_t Follow(std::uint64_t now, const std::optional<Pose>& head, const SignHands& hands, bool up, bool quiet) {
        if (!up) press_ = {};
        if (touch_.Follow(now, head, hands, up && quiet)) {
            press_.Begin({kPadBack, kViewMs});
            tick_ = {.35f, 25};
        }
        return press_.Buttons(now);
    }
    Tick TakeTick() { return std::exchange(tick_, {}); }  // for both hands

private:
    WristTouch touch_;
    ActionHold press_;
    Tick tick_{};
};

}  // namespace core
