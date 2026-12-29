// The coating spray (core/spray_hand.h): the closed right hand aims it, its trigger sprays, and where it points chooses the way.
#include "core/ideas.h"
#include "xr/body_feed.h"
#include "xr/body_step.h"

namespace xr {

void BodyFeed::Spray(Step& s, const HandInput& right) {
    spray_at_.reset();
    spray_status_ = {};
    spray_status_.points = s.points.has_value();
    const auto on_self = s.duplicate || !s.weapon ? spray_ : core::SprayOut(s.arms);  // a reply that says nothing changes nothing
    const bool here = on_self && InWorld() && focused_ && !held_ && !s.centred && s.weapon.value_or(armed_) && core::Ideas::On(core::Idea::Spray);
    if (!here) {
        // Another thing in the hand ends all of it. A menu, a lost controller or a reply that says nothing lets go of no trigger.
        if (!core::Ideas::On(core::Idea::Spray) || (!on_self && s.weapon && !s.duplicate)) spray_hand_ = {};
        else spray_hand_.Rest(s.now);
        spray_grip_ = false;
        return;
    }
    auto& keys = s.pad.keys;
    spray_grip_ = right.active && !right.squeeze_inactive && right.squeeze > (spray_grip_ ? .4f : .6f);
    std::optional<bool> wants;
    const auto& eyes = s.eyes_before_turn;
    const auto head = eyes.rotation && eyes.position ? std::optional(core::Pose{*eyes.rotation, *eyes.position}) : std::nullopt;
    if (const auto axes = head ? core::FloorAxesOf(*head) : std::nullopt; axes && s.points) {
        const bool carries = hand_uses_[0] == core::HandUse::Cargo && !near_cargo_[0];
        const auto at = spray_hand_.At(*head, *axes, *s.points, carries && s.physical[0] ? std::optional(s.physical[0]->position) : std::nullopt,
                                       carries && !s.physical[0]);
        if (at) wants = *at != core::SprayAt::Ahead;
    }
    // The trigger itself, not what is left of it in the keys: only his finger lets go.
    const auto pulls = right.active && !right.trigger_inactive ? std::optional(right.trigger >= 30.5f / 255) : std::nullopt;
    const auto does = spray_hand_.Follow(s.now, spray_grip_ || keys.left_trigger > 30, pulls, on_self, wants);
    spray_status_.pulls = pulls.value_or(false);
    spray_status_.change = does.change;
    if (does.shut || (does.aim && !does.fire)) keys.right_trigger = 0;
    spray_status_.fire = does.aim && keys.right_trigger > 30;
    if (!does.aim) return;
    if (wants) spray_at_ = spray_hand_.last();
    keys.left_trigger = 255;
    if (does.change) keys.buttons |= core::kPadX;
}

}  // namespace xr
