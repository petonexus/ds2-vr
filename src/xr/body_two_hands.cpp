// A ladder that both hands hold: closing them shows its preview, they give it its direction and its length, and opening them lays it.
// The left one alone does the same, on the ladder that the right one carries, and its glove stays there (core/two_hand_aim.h).
#include <algorithm>
#include <optional>

#include "core/body_request.h"
#include "xr/body_step.h"

namespace xr {

void BodyFeed::SetLadderPlacement(core::LadderPlacement mode) {
    if (ladder_mode_ == mode) return;
    ladder_mode_ = mode;
    ladder_sight_.reset();
    if (!placement_.ladder()) return;
    placement_.Interrupt();  // require fresh trigger presses, even if a menu click was still held
    ForgetPlant();
    ladder_length_.Cancel();
    two_hands_.Cancel();
    left_on_ladder_.reset();
    both_raise_ = false;
}

// Stand already moved both the eyes and the controller into the same frame.
// Only the placement ray changes. The player's visible hands stay on their real grips.
void BodyFeed::AimLadder(Step& s) {
    auto& ray = s.grips.aim_right;
    if (ladder_mode_ == core::LadderPlacement::Head) {
        ray.reset();
        if (!s.aiming_hand || !focused_ || !s.head.rotation || !s.head.position || !placement_.preparing(s.physical_keys.left_trigger))
            return ladder_sight_.reset();
        if (!placement_.holding_preview() || !ladder_sight_) ladder_sight_.emplace(*s.head.rotation);
        else ladder_sight_->Turn(*s.head.rotation);
        ray = core::Pose{ladder_sight_->Orientation(), *s.head.position};
        return;
    }
    if (ray) ray = core::LevelLadderAim(*ray);
}

// Before a stroke of the right hand can keep the aim, so that it keeps this one. `own` is where the right hand points.
void BodyFeed::AimWithBoth(Step& s, const std::optional<core::Pose>& own) {
    if (!lay_by_both || lay_by_both->load() == 0 || !focused_ || held_ || !InWorld() || !placement_.ladder() || plant_landed_ ||
        placement_.waiting_for_release(s.physical_keys.left_trigger)) {
        left_on_ladder_.reset();
        return two_hands_.Cancel();
    }
    core::TwoHandAim::Sample now{s.now, {}, {}, {}, own, s.physical_keys.left_trigger > PlacementTriggers::kPressed, plant_accepted_,
                                 lay_by_left && lay_by_left->load() != 0};
    const bool seen = s.aiming_hand && s.head.position && !ledge_pull_.holding() && !ears_.has_squeeze() && !wheel_open_;
    if (seen) now.eyes = *s.head.position;
    for (std::size_t side = 0; side < now.hands.size(); ++side) {
        const auto& input = side ? s.controllers.input.right : s.controllers.input.left;
        if (!seen || !s.grips.grips[side] || !input.active || input.squeeze_inactive || hand_uses_[side] == core::HandUse::Cargo) continue;
        now.hands[side] = s.grips.grips[side]->position;
        now.grips[side] = side ? std::max(input.squeeze, wheel_fist_) : input.squeeze;  // it may hold the ladder since the wheel
    }
    two_hands_.Follow(now);
    if (!two_hands_.left()) left_on_ladder_.reset();
    else if (!left_on_ladder_) {  // in the axes of the right hand, which carries the ladder
        const auto& right = *s.grips.grips[1];
        const auto back = core::Conjugate(right.orientation);
        left_on_ladder_ = core::Placed({back, core::Rotate(back, right.position) * -1.f}, *s.grips.grips[0]);
        walking_ticks_[0] = {.35f, 25};
    }
    if (two_hands_.aim()) s.grips.aim_right = two_hands_.aim();
}

// Every finger of a closed hand lies round the ladder, as on a rung. By the grip alone three do, and the index and the thumb stand off,
// which he wanted better on 26 December 2026. The glove that is on the ladder goes with it, wherever his hand goes to pull it long.
void BodyFeed::DrawOnLadder(core::GripSample& drawn) const {
    if (!two_hands_.aim()) return;
    drawn.curls[1].grip = std::max(drawn.curls[1].grip, wheel_fist_);
    for (auto& curl : drawn.curls) curl = core::Around(curl, core::kAroundRung);
    if (left_on_ladder_ && drawn.grips[0] && drawn.grips[1]) drawn.grips[0] = core::Placed(*drawn.grips[1], *left_on_ladder_);
}

// Once the arms have answered. The triggers do for these hands what they do for one.
void BodyFeed::LayWithBoth(Step& s, core::PadKeys& trigger) {
    if (!two_hands_.aim()) {
        both_raise_ = false;
        return;
    }
    // A grip on the ladder is no button of the game.
    s.pad.keys.buttons &= static_cast<std::uint16_t>(~(core::kPadLeftShoulder | core::kPadRightShoulder));
    if (trigger.left_trigger <= PlacementTriggers::kPressed) {
        // A preview that something took away comes back with a new pull only, as for a finger.
        const bool anew = both_raise_ && !placement_.previewing() && !two_hands_.pressed() && !s.duplicate;
        trigger.left_trigger = anew ? 0 : 255;
        both_raise_ = !anew;
    } else both_raise_ = false;
    if (two_hands_.Presses(s.now)) trigger.right_trigger = 255;
    if (two_hands_.pressed() == s.now) walking_ticks_ = {core::Tick{.7f, 45}, core::Tick{.7f, 45}};
}

}  // namespace xr
