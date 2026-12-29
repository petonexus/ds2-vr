// The watch while a menu, the map or a scene stands on the flat screen.
#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

#include "xr/body_step.h"

namespace xr {

// Everything here belongs to this object and not to the gestures of the walk: a menu clears those in every frame.
void BodyFeed::TouchWatchOnScreen(Step& s) {
    const auto& eyes = s.eyes_before_turn;
    const auto head = eyes.rotation && eyes.position ? std::optional(core::Pose{*eyes.rotation, *eyes.position}) : std::nullopt;
    core::SignHands hands;
    bool open = true;
    for (std::size_t side = 0; side < 2; ++side) {
        const auto& input = side ? s.controllers.input.right : s.controllers.input.left;
        const bool there = s.physical[side] && input.active && !input.squeeze_inactive && !input.trigger_inactive;
        hands[side] = {there ? s.physical[side] : std::nullopt, s.grips.curls[side], input.thumb_known, false};
        open = open && input.squeeze <= .35f && input.trigger <= .1f;
    }
    const bool at_ear = ears_.at_left_ear() || ears_.at_right_ear();
    const auto& left = s.controllers.input.left;  // not the pad's stick: a list has made arrows of that one by now
    const bool quiet = open && !at_ear && !ears_.on_wheel() && !wheel_open_ && !left.menu && std::hypot(left.stick_x, left.stick_y) <= .3f;
    s.pad.keys.buttons |= screen_touch_.Follow(s.located, head, hands, hears_screen(), quiet);
}

}  // namespace xr
