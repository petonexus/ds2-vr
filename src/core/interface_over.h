// The game's whole interface laid over the view, so that its markings lie on what they mark.
#pragma once

#include <cmath>
#include <optional>

#include "core/panel_place.h"

namespace core {

// The game places its markings for its own camera and lens. `game` is how that camera is turned as seen from `head`, the head
// that the picture was drawn from: on foot it follows the look and never tilts to a side, but on a ride, a ladder or a rope it
// goes its own way, whatever the head does. Until it has been read, it is taken to look where the head looks, level.
// The lens is not the headset's: `across` is the tangent of half of its width. `ratio` is the picture's height over its width.
inline PanelPlane InterfaceOver(const Pose& head, const std::optional<Quat>& game, float across, float ratio, float away) {
    if (game) {
        const auto look = Multiply(head.orientation, *game);
        return {{look, head.position + Rotate(look, {0, 0, -away})}, 2 * away * across, 2 * away * across * ratio};
    }
    const auto forward = Rotate(head.orientation, {0, 0, -1});
    const float level = std::hypot(forward.x, forward.z), width = 2 * away * across;
    auto turned = head.orientation;
    if (level > .02f) {  // straight up or down there is no level to keep
        const Vec3 right{-forward.z / level, 0, forward.x / level};
        turned = FromAxes(right, Cross(right, forward), forward * -1);
    }
    return {{turned, head.position + forward * away}, width, width * ratio};
}

}  // namespace core
