#include "xr/body_feed.h"

#include <cmath>

#include "core/ideas.h"
#include "xr/pad_sample.h"

namespace xr {

// Puts the head and the hands where the player has turned and walked to.
void BodyFeed::Stand(core::HeadSample& head, core::GripSample& grips, core::PadSample& pad, bool both_active, bool allow_turn, std::int64_t display_time) {
    if (head_center_.centred() != centred_) {
        stance_.Centre();
        // A different origin is not a physical rise. Keep the native stance and retire the old toggle.
        head_down_.Reset();
        crouch_ = {};
    }
    if (pad.time < last_ || pad.time - last_ > 200) {
        vehicle_.reset();
        wheel_confirmed_ = false;
    }
    constexpr std::uint64_t kRideReportMs = 100;
    if (vehicle_ == true && (pad.time < vehicle_at_ || pad.time - vehicle_at_ > kRideReportMs)) vehicle_.reset();
    const bool driving = InWorld() && vehicle_.value_or(false);
    if (!driving || !wheel_confirmed_ || head_center_.centred() != centred_ || grips.losses != losses_) wheel_ = {};
    centred_ = head_center_.centred();
    const bool steering = InWorld();
    const auto& [left, right] = pad.sticks;
    const auto tracked = head.rotation ? std::optional(core::Pose{*head.rotation, head.position.value_or(core::Vec3{})}) : std::nullopt;
    constexpr float kFull = 32767;
    const float turn = right.x / kFull;
    const auto hand = [&](std::size_t side) {
        const bool free = hand_uses_[side] == core::HandUse::Free && !near_cargo_[side] && !(grips.paused >> side & 1);
        return core::MouthBreath::Hand{grips.grips[side], grips.curls[side].grip, free, hand_uses_[side] == core::HandUse::Strap};
    };
    const bool breath = breath_.Follow(head.position ? tracked : std::nullopt, {hand(0), hand(1)},
                                       steering && breath_open_ && focused_ && !held_ && !driving && !on_zipline_ && !on_ladder_ &&
                                           !on_rope_ && !armed_ && !grenade_ && !magazines_.pickup && !moves_.drink.given(),
                                       pad.time);
    // A hand at the mouth holds the breath, and its fingers do nothing else.
    if (breath_.holds(0)) pad.keys.left_trigger = 0;
    if (breath_.holds(1)) pad.keys.right_trigger = 0;
    // Truck steering keeps the seated head and hands in the same place in the cab.
    const float walk = steering && (!driving || (wheel_confirmed_ && !truck_)) ?
                       std::hypot(left.x / kFull, left.y / kFull) : 0;
    ride_fires_ = false;
    if (driving) {
        const bool down = FiresFromRide(pad.sticks);
        ride_fires_ = down && may_fire_ && wheel_confirmed_ && (truck_ || motorcycle_) && focused_ && !held_ &&
                      core::Ideas::On(core::Idea::VehicleFire);
        may_fire_ |= !down;  // the crouch that he came with is no shot
        // The wheel is for hands that hold neither the truck's lever nor the motorcycle's handlebar.
        wheel_.Drive(pad, grips, focused_ && !held_ && both_active && !lever_.Holding() && !bars_.Any() ? head.position : std::nullopt, !wheel_confirmed_);
        // Two closed hands on a wheel are the same two buttons on the pad, so only what the thumb says goes on.
        if (ride_fires_) pad.keys.buttons |= core::kPadRightShoulder;
    } else if (steering) {
        may_fire_ = false;
        if (on_zipline_ || zipline_grips_) pad.keys.buttons &= static_cast<std::uint16_t>(~(core::kPadLeftShoulder | core::kPadRightShoulder));
        // With no recent action, do not turn a pair of grips into two pedals.
        // A hand near a free piece of cargo takes the piece, so it does not hold a strap with the other one. With a weapon out
        // the grips hold the gun instead.
        if ((!vehicle_ || near_cargo_[0]) && !armed_) pad.keys.buttons &= static_cast<std::uint16_t>(~core::kPadLeftShoulder);
        if ((!vehicle_ || near_cargo_[1]) && !armed_) pad.keys.buttons &= static_cast<std::uint16_t>(~core::kPadRightShoulder);
        for (std::size_t side = 0; side < 2; ++side) {
            if (breath_.holds(side)) pad.keys.buttons &= static_cast<std::uint16_t>(~(side ? core::kPadRightShoulder : core::kPadLeftShoulder));
        }
        // The last arms reply may survive the panel or loss of focus. It must not press a trigger by itself.
        ForTheWorld(pad, armed_, aiming_ && focused_ && !held_);
        if (on_zipline_ || zipline_down_) pad.keys.buttons &= static_cast<std::uint16_t>(~core::kPadRightShoulder);
    }
    // Every ride of the game has its scanner on the same button as on foot: the board, the motorcycle and the truck.
    buttons_.Apply(pad.time, steering && focused_ && !held_ && !on_zipline_, ears_.TakeScan(), pad.keys);
    // The native mapping has decided whether the gesture was a crouch, jump or scan.
    const bool available = allow_turn && (steering || InRoom()) && focused_ && !held_ &&
                           !(pad.keys.buttons & (core::kScanButton | core::kPadRightShoulder | core::kPadStart));
    if (available && InRoom()) pad.sticks.right = {};  // the mod turns the view there too
    const auto step = turn_clock_.Advance(pad.time, display_time);  // the headset's clock: the tick moves in 16 ms steps
    stance_.Update(tracked, turn, walk, step.seconds, available && step.continuous);
    last_ = pad.time;
    // Bending the knees in the room crouches the player, and straightening them stands it up. Only the world has a crouch,
    // and a press of the stick down is one too. The panel takes the controls, so then there is no crouch: the head is followed
    // all the same, and answered when the panel lets go.
    const bool down = head_down_.Follow(head.position ? std::optional(head.position->y) : std::nullopt);
    const bool crouching = steering && !held_ && !driving && !on_zipline_ && !on_ladder_ && !on_rope_;
    const bool stick = crouching && (pad.keys.buttons & core::kPadRightShoulder);
    if (crouching && (head.position || stick) && crouch_.Follow(down, crouched_, pad.time, stick && !stick_crouch_))
        pad.keys.buttons |= core::kPadRightShoulder;
    stick_crouch_ = stick;
    // After the crouch has looked at the button: this is the same one, held.
    if (breath_press_.Follow(breath, run_word_ ? std::optional(run_word_->crouched) : std::nullopt, down, crouching && focused_, pad.time))
        pad.keys.buttons |= core::kPadRightShoulder;
    if (tracked) {
        if (head.position) {
            grips.head = stance_.Place(*tracked);  // the neck carries the shoulders in the body's frame
            head.position = stance_.OverTheBody(*tracked).position;
        }
        head.turned = stance_.degrees();
    }
    for (auto& grip : grips.grips) if (grip) grip = stance_.OverTheBody(*grip);
    if (grips.aim_right) grips.aim_right = stance_.OverTheBody(*grips.aim_right);
}

}  // namespace xr
