// The compass on foot and on a ride, and the sticks, pedals and lever of each vehicle.
#include <utility>

#include "core/body_request.h"
#include "core/far_mark.h"
#include "core/ideas.h"
#include "xr/body_step.h"

namespace xr {

// The walking compass is a second way to mark, independent of the wheel's Look far action. Wait for this
// sample's hand report, so drawing an item on the same frame still gets the trigger. Never borrow a pedal.
void BodyFeed::PressCompassMark(Step& s) {
    auto& mark = compass_;
    if (!mark.offer && !mark.holds) return;
    const auto& right = s.thumb;
    // Menus may supply a synthetic zero. Only a real release returns a taken trigger to the next action.
    const bool tracked = InWorld() && !held_ && !wheel_open_ && !s.controllers.input.left.menu && s.pedal_tracked[1] &&
                         !(s.grips.paused & 2) && right.trigger >= 0 && right.trigger <= 1;
    const bool released = tracked && right.trigger <= .08f;
    const bool ready = mark.offer && shows_interface() && ride_visor() == RideVisor::Hidden && !carrier_ &&
        tracked && s.pedal_tracked[0] && !s.grips.paused && !s.centred && s.same_tracking &&
        !s.pad.keys.buttons && !s.other_buttons && s.physical_keys.left_trigger <= 20 &&
        !right.squeeze_inactive && right.squeeze <= .2f && !sight_ && !placement_.owns_triggers() && !s.guarding &&
        !s.strap_in_use && !s.moves && !s.reload && !s.punch && !s.cargo_attack;
    // A second XR sample in this game tick carries no new hand report. Keep the existing tap or opening, but
    // leave the decision to the next accepted sample. A menu, lost hand or competing control still cancels it.
    if (ready && s.duplicate) {
        if (mark.armed || mark.holds) s.pad.keys.right_trigger = 0;
        return;
    }
    if (released) mark.holds = false;
    const bool available = ready && core::BareHands(s.arms) &&
        !core::Clung(s.arms) && !core::Hurt(s.arms) && core::CargoOffered(s.arms) == std::array{false, false};
    if (!available) mark.armed = false, mark.press = {};
    // Own even the initial travel, before it could take a strap. A refused pull cannot retry itself.
    if (mark.armed && !released) mark.holds = true;
    const bool first = mark.armed && right.trigger >= .55f;
    if (first) {
        mark.armed = false;
        if (mark.offer(true)) mark.press.Begin(core::FarMark::kPress);
    }
    const auto tap = mark.press.Buttons(s.located);
    if (released) mark.armed = available && !tap;
    if (mark.holds) s.pad.keys.right_trigger = 0;
    if (tap && !first && !mark.offer(false)) mark.press = {};
    else s.pad.keys.buttons |= tap;
}

// X normally dismounts. Take it before the steering controls see an exit, including a hold that outlives the visor.
// Require a fresh press while the native marker is available. A refused press must never turn into a later action.
void BodyFeed::ReadRideMark(Step& s) {
    const auto& left = s.controllers.input.left;
    const bool open = ride_visor() == RideVisor::Full;
    const bool bound = focused_ && left.active && !left.primary_inactive && s.grips.grips[0] && !(s.grips.paused & 1);
    if ((open || visor_armed_) && left.primary) visor_holds_x_ = true;  // X and a lost ear pose can arrive together
    if (visor_holds_x_) s.pad.keys.buttons &= static_cast<std::uint16_t>(~core::kPadX);
    if (!open || !bound || !can_mark_ || left.menu || wheel_open_) visor_press_ = {};
    else if (left.primary && visor_armed_) visor_press_.Begin(core::FarMark::kPress);
    s.ride_mark = visor_press_.Buttons(s.now) != 0;
    // Repeated taps must leave a neutral pad sample between them, never extend a pulse into a long press.
    const bool released = bound && !left.primary && !s.ride_mark;
    if (released) visor_holds_x_ = false;
    visor_armed_ = open && released;
}

void BodyFeed::ReadRide(Step& s) {
    s.reported_vehicle = s.duplicate ? std::nullopt : core::InVehicle(s.arms);
    // A brief missing action can leave the vehicle under the player. Only a current camera report gives back the wheel.
    s.vehicle = s.duplicate || (vehicle_ == true && !s.reported_vehicle) ? vehicle_ : s.reported_vehicle;
    s.wheeled = s.duplicate ? wheel_confirmed_ : core::WheeledRide(s.arms);
    s.truck = s.duplicate ? truck_ : core::TruckRide(s.arms);
    s.motorcycle = s.duplicate ? motorcycle_ : core::MotorcycleRide(s.arms);
    s.changed_ride = wheel_confirmed_ && s.wheeled && (s.truck != truck_ || s.motorcycle != motorcycle_);
    if (!s.duplicate) {
        const bool carrier = core::CarrierRide(s.arms);
        if (s.ride_mark && (carrier != carrier_ || s.reported_vehicle != vehicle_ || core::BoardRide(s.arms) != board_)) {
            s.ride_mark = false;
            visor_press_ = {};
        }
        carrier_ = carrier;
    }
    if (InWorld() && truck_ && !s.truck) buttons_.CancelScan(s.pad.keys);
}

void BodyFeed::Drive(Step& s) {
    // Losing the ride clock takes back the steering mode. A held pedal still needs a tracked release or a confirmed exit.
    s.vehicle_pedals = InWorld() && (s.vehicle == true || (!s.vehicle && vehicle_at_));
    if (s.vehicle_pedals) {
        // A loss between two game ticks still cancels the held pedal. A rejected opening cannot give it back.
        for (std::size_t i = 0; i < vehicle_pedal_blocked_.size(); ++i) {
            if (!s.pedal_tracked[i]) vehicle_pedal_blocked_[i] = true;
            else if (!s.duplicate && !s.physical_pedals[i]) vehicle_pedal_blocked_[i] = false;
        }
    } else if (s.vehicle == false) vehicle_pedal_blocked_ = {};
    if (!s.wheeled || s.changed_ride) wheel_ = {};
    // Only the current truck reply can add steering, never a retained ride action or an exit press.
    if (s.cab_hand && s.truck) lever_.Drive(s.pad, s.grips, s.controllers, s.duplicate, core::TruckHandle(s.arms), s.cab_controls);
    else if (held_ || s.leaving || s.centred || !focused_) lever_.LetGo(held_ ? "panel" : s.leaving ? "exit_button" : s.centred ? "recentred" : "no_focus");
    else if (s.vehicle == false || s.motorcycle) lever_.LetGo("left_truck");
    else lever_.Miss(s.now);  // a missing reply only pauses it
    DriveBars(s);
}

void BodyFeed::DriveBars(Step& s) {
    if (s.bar_hands && s.motorcycle) {
        const auto& eyes = s.eyes_before_turn;
        const auto head = eyes.position && eyes.rotation ? std::optional(core::Pose{*eyes.rotation, *eyes.position}) : std::nullopt;
        bars_.Drive(s.pad, {s.grips, s.physical, head, s.controllers, core::Handlebar(s.arms), s.duplicate, s.bar_controls});
    } else if (held_ || s.leaving || s.centred || !focused_) {
        bars_.LetGo(held_ ? "panel" : s.leaving ? "exit_button" : s.centred ? "recentred" : "no_focus");
    } else if (s.vehicle == false || s.truck) bars_.LetGo("left_bike");
    else bars_.Miss(s.now);
}

void BodyFeed::JumpBoard(Step& s) {
    // The physical Menu press has already claimed the controls while the panel is timing it.
    const bool rides = board_ && vehicle_ == true;
    const bool his = s.board_gestures && InWorld() && focused_ && !held_ && !s.centred && !s.leaving;
    const bool jumps = rides && his && core::Ideas::On(core::Idea::BoardJump);
    std::array<std::optional<core::Vec3>, 2> hands;
    for (std::size_t side = 0; side < hands.size(); ++side) if (s.physical[side]) hands[side] = s.physical[side]->position;
    if (board_jump_.Follow(s.located, s.eyes_before_turn.position, hands, jumps)) s.pad.keys.buttons |= core::kPadA, Did(core::Taken::Board, "BoardJump");
    const auto& eyes = s.eyes_before_turn.position;
    if (board_boost_.Follow(s.located, eyes ? std::optional(eyes->y) : std::nullopt, s.pad.keys.right_trigger > 30,
                            (s.physical_keys.buttons & core::kPadLeftStick) != 0, turbo_word_, rides, his))
        s.pad.keys.buttons |= core::kPadLeftStick, Did(core::Taken::Board, "Turbo");
    // The game can reject a second arms sample at the same tick. It neither starts nor cancels a tracked squeeze.
    const auto piece = std::exchange(board_piece_, std::nullopt);
    const bool current = s.reported_vehicle == true && s.weapon == false;
    if (rides && his && (current || s.duplicate) && s.same_tracking && eyes && piece && piece->side < 2 &&
        !s.other_buttons && !s.pad.keys.buttons && !wheel_open_ && !shows_interface() && !pad_.id.empty() &&
        !s.controllers.input.left.menu && !s.grips.paused && core::Ideas::On(core::Idea::Beside)) {
        const auto side = piece->side;
        const auto& hand = side ? s.controllers.input.right : s.controllers.input.left;
        if (!hands[side] || !hand.active || hand.squeeze_inactive) board_reach_ = {};
        else if (!s.duplicate && board_reach_.Follow(s.located, *piece, *hands[side] - *eyes, hand.squeeze))
            s.pad.keys.buttons |= core::kPadY;
    } else board_reach_ = {};
    if (!lean_enabled_) return;
    const auto& rotation = s.eyes_before_turn.rotation;
    if (s.reported_vehicle && !board_) board_lean_ = {};
    // A missing action can keep the ride alive for turbo. Only a current board report can add steering.
    else if (!rides || !his || (!s.reported_vehicle && !s.duplicate) || !s.board_controls || !eyes || !rotation || pad_.id.empty() ||
             board_boost_.crouches() || (s.pad.keys.buttons & core::kPadA)) board_lean_.Interrupt();
    else board_lean_.Drive(s.located, {*rotation, *eyes}, s.pad.sticks.left, s.duplicate);
}

void BodyFeed::PressRide(Step& s) {
    if (s.ride_mark) {
        if ((s.vehicle == true || carrier_) && !s.changed_ride && !s.centred) s.pad.keys.buttons |= core::kPadX;
        else visor_press_ = {};
    }
    if (s.vehicle == true && (!s.wheeled || vehicle_ != true || s.changed_ride)) {
        // The riding action can outlive its camera, so keep the thumb deflection on either edge.
        s.pad.sticks.left = s.sticks.left;
    } else if ((s.raw_vehicle_stick || s.changed_stick) && vehicle_ == true && s.vehicle == false) {
        core::PadSample walking{s.now, s.sticks};
        ForTheWorld(walking);
        s.pad.sticks.left = walking.sticks.left;
    }
    // A fresh reply with no action cannot renew a virtual support grip. Rejected duplicate samples keep the last input.
    const bool lost_support = s.vehicle == true || arms_.id.empty() ||
                              (s.arms.starts_with("{\"ok\": true") && core::Aiming(s.arms) != true);
    if (s.triggers && (held_ || (armed_ ? lost_support : (s.strap_in_use && !s.both_straps) || !core::StrapsClear(s.arms)))) {
        s.pad.keys.left_trigger = s.physical_keys.left_trigger;
        s.pad.keys.right_trigger = s.physical_keys.right_trigger;
    }
    if (s.vehicle_pedals) {
        if (!s.pedal_tracked[0] || vehicle_pedal_blocked_[0]) s.pad.keys.left_trigger = 0;
        if (!s.pedal_tracked[1] || vehicle_pedal_blocked_[1]) s.pad.keys.right_trigger = 0;
    }
}

void BodyFeed::Throttle(Step& s) {
    const auto& right = s.controllers.input.right;
    const auto& left = s.controllers.input.left;
    if (s.motorcycle && motorcycle_ && s.vehicle_pedals && InWorld() && !held_ && !s.centred && s.same_tracking &&
        s.before == stance_.degrees() && !s.other_buttons && s.pedal_tracked[0] && s.pedal_tracked[1] &&
        !left.squeeze_inactive && !right.squeeze_inactive && !vehicle_pedal_blocked_[1] &&
        !s.physical_pedals[0] && !s.physical_pedals[1] && !(bars_.Both() && s.grips.paused)) {
        const core::GripSample tracked{.time = s.now, .grips = s.physical, .curls = s.grips.curls, .paused = s.grips.paused};
        if (bars_.TakeBoth()) throttle_.Open();
        throttle_.Drive(s.pad, tracked, wheel_.Holding() || bars_.Both(), s.duplicate);
    } else if (!bars_.Both()) throttle_ = {};  // hands on the bar only pause it: the brake or a lost hand, and it is as they left it
    else if (s.physical_pedals[1]) throttle_.Rest();
}

}  // namespace xr
