// What the player has taken, and what his hands did of it, for the tips of the tutorial (core/tips.h). Only what the game said last counts.
#include "core/gun_events.h"
#include "core/hand_grab.h"
#include "core/head_moves.h"
#include "xr/body_feed.h"
#include "xr/body_step.h"

namespace xr {
namespace {

// His shoulder is taken from the head, as the room has both.
bool OverHisShoulder(const core::Pose& head, std::size_t side, core::Vec3 hand) {
    const auto axes = core::FloorAxesOf(head);
    if (!axes) return false;
    const auto shoulder = head.position + axes->right * (side ? .18f : -.18f) - axes->forward * .08f - core::Vec3{0, .25f, 0};
    return core::BehindTheShoulder(hand, shoulder, axes->forward, {0, 1, 0});
}

}  // namespace

std::optional<core::Taking> BodyFeed::taken() const {
    using enum core::Taken;
    if (!focused_ || held_) return {};
    if (map_two_) return core::Taking{Map};
    if (!InWorld()) return {};
    if (on_ladder_) return core::Taking{Climb};
    if (on_rope_) return core::Taking{Rope};
    if (vehicle_ == true) {
        if (board_) return core::Taking{Board};
        if (truck_) return core::Taking{Truck};
        return motorcycle_ ? std::optional(core::Taking{Motorcycle}) : std::nullopt;
    }
    if (armed_) {
        if (spray_) return core::Taking{Spray};
        if (grenade_) return core::Taking{Grenade, immersive_grenades_};
        if (gun_.id) return core::Taking{Gun, manual_reload_ && hand_fed_};
        return placement_.ladder() && !TriggerLadder() ? std::optional(core::Taking{LadderTool}) : std::nullopt;
    }
    // Beside a free piece the game's word for a hand is the same as with one in it.
    for (std::size_t side = 0; side < 2; ++side)
        if (hand_uses_[side] == core::HandUse::Cargo && !near_cargo_[side]) return core::Taking{Cargo};
    return {};
}

// Once per frame, after all of it. The gestures that are a press of a button in the end say it where they press (Did). A box is let go by
// the measures that the arms have for it: in a swing it flies, and behind the shoulder it is stowed.
void BodyFeed::NoteDeeds(const Step& s) {
    using enum core::Taken;
    if (held_ || !focused_) return;
    const auto goes_on = [&](bool now, core::Taken what, std::string_view tip) { if (now) deeds_.doing |= core::LessonBit(what, tip); };
    if (map_two_ && map_hands_.moves()) goes_on(true, Map, map_hands_.both() ? "MapBoth" : "MapDrag");
    if (!InWorld()) return;

    const bool gun = armed_ && gun_.id, by_hand = manual_reload_ && hand_fed_;
    constexpr auto kAimedPull = core::gun::kAimRequest | core::gun::kFireRequest;
    const bool fires = (requests_ & kAimedPull) == kAimedPull;
    goes_on(gun && sight_, Gun, "RightGrip");
    goes_on(gun && aiming_, Gun, "HoldGun");
    goes_on(armed_ && by_hand && reload_.Carrying(s.located), Gun, "Magazine");
    // Neither a B with a full magazine nor a reload that the game begins by itself (R42-11 of the review).
    if (s.physical_keys.buttons & core::kPadB) b_at_ = s.now;
    if (armed_ && !by_hand && b_at_ && s.now - *b_at_ <= 600 && s.arms.find("\"reloading\": true") != s.arms.npos) Did(Gun, "BMagazine");
    goes_on(armed_ && left_on_ladder_.has_value(), LadderTool, "LadderLeft");
    if (immersive_grenades_ ? grenade_grip_.Throwing() : grenade_ && fires) Did(Grenade, immersive_grenades_ ? "Grenade" : "RightGrip");
    goes_on(spray_.value_or(false) && fires && spray_at_ && *spray_at_ != core::SprayAt::Ahead, Spray, "Spray");  // over what is his, as the tip says

    const bool rides = vehicle_ == true;
    if (rides && board_ && ride_piece_ && (s.physical_keys.buttons & core::kPadA)) Did(Board, "A");
    goes_on(rides && motorcycle_ && bars_.Both(), Motorcycle, "Handlebar");
    goes_on(rides && motorcycle_ && s.physical_pedals[1] > 30, Motorcycle, "RightTrigger");
    goes_on(rides && truck_ && lever_.Holding(), Truck, "Lever");
    goes_on(rides && truck_ && s.physical_pedals[1] > 30, Truck, "RightTrigger");

    const auto& eyes = s.eyes_before_turn;
    const auto head = eyes.rotation && eyes.position ? std::optional(core::Pose{*eyes.rotation, *eyes.position}) : std::nullopt;
    for (std::size_t side = 0; side < 2; ++side) {
        const bool carries = hand_uses_[side] == core::HandUse::Cargo && !near_cargo_[side];
        if (carried_[side] && s.grips.swings[side]) Did(Cargo, "ThrowBox");
        else if (carried_[side] && !carries && head && s.physical[side] && OverHisShoulder(*head, side, s.physical[side]->position)) Did(Cargo, "Stow");
        if (!s.duplicate) carried_[side] = carries;
    }
}

}  // namespace xr
