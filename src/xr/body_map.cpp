// The game's map on the flat screen, moved and zoomed by closed hands through the stick and the triggers that do it anyway.
#include <cmath>
#include <optional>

#include "core/ideas.h"
#include "xr/body_step.h"

namespace xr {

// After EarPad, which reads the thumb: a push made here must not open the wheel or turn into the D-pad.
void BodyFeed::GrabMap(Step& s) {
    const auto hand = [&](std::size_t side) {
        const auto& input = side ? s.controllers.input.right : s.controllers.input.left;
        const auto& grip = s.grips.grips[side];
        return core::MapHands::Hand{grip ? std::optional(grip->position) : std::nullopt,
                                    focused_ && input.active && !input.squeeze_inactive ? std::optional(input.squeeze) : std::nullopt};
    };
    const auto& left = s.controllers.input.left;
    const bool thumb = left.active && !left.stick_inactive && std::hypot(left.stick_x, left.stick_y) > .3f;
    // A new centre moves the hands without a movement of theirs.
    const bool map = core::Ideas::On(core::Idea::Map) && menu_ == core::MenuStick::TerminalMap && focused_ && !held_ && !ears_.on_wheel() && head_center_.centred() == centred_;
    const bool both = core::Ideas::On(core::Idea::MapBoth);
    using Context = core::MapHands::Context;
    const auto context = map ? Context::Map : menu_ == core::MenuStick::Analog ? Context::World : Context::Menu;
    map_hands_.Follow(s.head.rotation && s.head.position ? std::optional(core::Pose{*s.head.rotation, *s.head.position}) : std::nullopt,
                      {hand(0), hand(1)}, context, thumb, s.pad, both);
    map_two_ = map && both;
}

}  // namespace xr
