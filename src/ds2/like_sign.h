// The small thumb over the hand whose like the game has just taken, while `set idea.likesign 1`.
#pragma once

#include <cstdint>
#include <optional>

#include "core/ideas.h"
#include "core/like_rise.h"
#include "ds2/like_action.h"
#include "xr/hand_spaces.h"

namespace ds2 {

struct LikeSign {
    std::optional<core::PanelPlane> plane;  // where it is now, if anywhere

    // Once per frame. `hand` is the controller of the last like, with `head` in the headset's space.
    void Follow(const xr::HandPose& hand, const core::Pose& head, bool may, std::uint64_t now) {
        plane = rise_.Follow(LikesGiven(), hand.valid && hand.tracked ? std::optional(hand.pose.position) : std::nullopt, head,
                             may && core::Ideas::On(core::Idea::LikeSign), now);
    }

private:
    core::LikeRise rise_;
};

}  // namespace ds2
