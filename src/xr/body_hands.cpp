// Straps, bare fists, a held crate and throws: what the hands do on foot without a gun.
#include <algorithm>

#include "core/body_request.h"
#include "core/gun_events.h"
#include "xr/body_step.h"

namespace xr {

void BodyFeed::PullStraps(Step& s) {
    // A strap uses only that hand. Waiting for the current arms reply keeps the generated trigger out of other actions.
    const bool straps_allowed = InWorld() && !held_ && focused_ && !on_rope_ && !on_ladder_ && !on_zipline_ &&
                                !ledge_pull_.holding() &&
                                !s.centred && s.before == stance_.degrees() && vehicle_ == false && backpack_ &&
                                s.eyes_before_turn.rotation && s.eyes_before_turn.position && !s.other_buttons;
    for (std::size_t i = 0; i < straps_.size(); ++i) {
        const auto& input = i ? s.controllers.input.right : s.controllers.input.left;
        const bool ears = !i && ears_.has_squeeze();  // the lower end of the ear's spot is the upper end of the strap's
        if (straps_allowed && !ears && s.pedal_tracked[i] && !input.squeeze_inactive && s.grips.losses[i] == losses_[i] && !s.physical_pedals[i]) {
            const core::Pose tracked{*s.eyes_before_turn.rotation, *s.eyes_before_turn.position};
            if (!s.repeated) straps_[i].Track(s.located, tracked, s.physical[i]->position, input.squeeze, hand_uses_[i], i);
            else if (!(input.squeeze >= .60f && input.squeeze <= 1)) straps_[i].LetGo();
        } else straps_[i] = {};
    }
    s.strap_in_use = straps_[0].Uses() || straps_[1].Uses();
    s.strap_asked = straps_[0].Requested() || straps_[1].Requested();
    // One hand at its strap may be about to pull it, and waits for that. Two of them hold both, at once, also while the game has only one yet.
    s.both_straps = !s.strap_asked && (straps_[0].Uses() || at_straps_[0]) && (straps_[1].Uses() || at_straps_[1]);
}

// Both gestures request a short B. The last arm report chooses at most one to track.
void BodyFeed::Strike(Step& s) {
    // A punch that has been thrown is still one while the player steers, or while a hand that swings back is out of sight. Only
    // another button, or something else to do for the hands, takes it back.
    const bool still = s.on_foot && !armed_ && !s.strap_asked && !ledge_pull_.holding() && !(s.other_buttons & kChoiceKeys);
    if (!s.gestures) {
        punch_.Cancel();
        if (!still) fist_strike_.Cancel();
        hip_.Cancel();
        cargo_strike_.Cancel();
        return;
    }
    const core::Pose tracked{*s.eyes_before_turn.rotation, *s.eyes_before_turn.position};
    const auto draw = [&] {
        if (Idle(s.sticks.left) && !s.controllers.input.left.trigger_inactive && !s.controllers.input.right.trigger_inactive &&
            !s.physical_keys.left_trigger && !s.physical_keys.right_trigger && !crouched_.value_or(false))
            s.recall = hip_.Press(s.located, tracked, s.hands);
        else hip_.Cancel();
    };
    if (!armed_ && (fists_ || fist_strike_.Engaged(s.located)) && !s.strap_asked && !s.controllers.input.left.squeeze_inactive && !s.controllers.input.right.squeeze_inactive) {
        if (hip_.Drawing(s.located)) punch_.Cancel();
        // While the left hand is out of sight its stick says nothing, and the arms still run.
        else s.punch = fist_strike_.Strike(ask_, s.located, tracked, s.hands, punch_, !Idle(s.sticks.left) || s.runs, s.against, s.swinging);
        if (!s.punch) draw();
        else hip_.Cancel();
    } else {
        punch_.Cancel();
        if (!still || !(fists_ || fist_strike_.Engaged(s.located))) fist_strike_.Cancel();
        if (moves_.holster.Away(s.located)) draw();  // the hand takes the gun again while the game still puts it away
        else hip_.Cancel();
    }
    // The trigger of the hand that holds it may be down: it is the game's own way to hold a piece. The other one is a strap or a guard.
    const bool crate_grip = strike_piece_ && s.physical[0] && s.physical[1] && !s.controllers.input.left.squeeze_inactive &&
                            !s.controllers.input.right.squeeze_inactive && core::CargoStrike::Holds(s.grips.curls[strike_piece_->side]);
    if (!armed_ && crate_grip && !s.strap_in_use && !s.physical_pedals[1 - strike_piece_->side]) {
        if (!s.repeated) s.cargo_attack = cargo_strike_.Press(s.located, tracked, s.hands, *strike_piece_, core::ReadFists(ask_(core::FistRequest())).reachable) && !s.swinging && !s.against;
    } else cargo_strike_.Cancel();
}

// The log says of each fast stroke beside an enemy what became of it.
void BodyFeed::NoteStrokes(const Step& s) {
    if (s.repeated) return;
    const bool fights = s.on_foot && !armed_ && !ledge_pull_.holding() && s.eyes_before_turn.position;
    const bool runs = s.swinging || s.runs || s.against;
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& curl = s.grips.curls[i];
        const bool crate = hand_uses_[i] == core::HandUse::Cargo, ready = strike_piece_ && strike_piece_->side == i;
        StrikeNotes::Hand hand{.closed = core::CargoStrike::Holds(curl), .crate = crate, .ready = ready, .begun = pressures_[i].struck};
        if (fights && s.physical[i] && hand_uses_[i] != core::HandUse::Unknown && (crate || !runs)) hand.from_eyes = s.physical[i]->position - *s.eyes_before_turn.position;
        hand.asked = crate ? ready && s.cargo_attack : s.punch && punch_.side() == i;
        hand.hindered = !s.gestures ? "another button, a turn or a hand out of sight" : runs ? "the arms were running" :
                        crate ? (!ready ? "the game had it not ready for a blow" : s.strap_in_use ? "a strap was in use" :
                                 s.physical_pedals[1 - i] ? "the other hand was on its trigger" : nullptr)
                              : !(fists_ || fist_strike_.Engaged(s.located)) ? "the hands were not free" :
                                s.strap_asked ? "a strap was in use" : hip_.Drawing(s.located) ? "the hand came from the holster" : nullptr;
        if (const auto text = strike_notes_.Track(i, s.now, hand, [&] { return core::ReadFists(ask_(core::FistRequest())); }))
            ask_("fists note " + *text);
    }
}

void BodyFeed::Swing(Step& s) {
    // Measure motion before retargeting the hands. Losing the context also cancels pending throws.
    if (!InWorld() || s.controllers.input.left.menu) PauseCargo();
    for (std::size_t i = 0; i < motion_.size(); ++i) {
        const auto& curl = s.grips.curls[i];
        const auto& input = i ? s.controllers.input.right : s.controllers.input.left;
        constexpr float kOpen = 0.4f;
        // Only a missing binding that had pressure needs to return.
        auto& pressure = pressures_[i];
        const bool grip = input.active && !input.squeeze_inactive, trigger = input.active && !input.trigger_inactive;
        if (grip) pressure.grip = input.squeeze > kOpen;
        if (trigger) pressure.trigger = input.trigger > kOpen;
        // A disconnected pose may arrive on a tick the game already accepted. Remember the
        // interruption per hand until an arm packet is actually accepted, even after recovery.
        pressure.interrupted |= s.grips.losses[i] != losses_[i];
        pressure.interrupted |= held_ || input.lost_pressure > kOpen || (!grip && pressure.grip) || (!trigger && pressure.trigger);
        if (pressure.interrupted && s.grips.grips[i]) s.grips.paused |= 1u << i;
        // A crate strike that the game began consumes this squeeze, even while the grip passes through partial pressure.
        const bool struck = pressure.struck;
        if (!s.repeated && !pressure.interrupted && s.physical[i] && grip && curl.grip <= kOpen && curl.index <= kOpen)
            pressure.struck = false, pressure.asked = 0;
        if (struck || !input.active || pressure.interrupted || straps_[i].Uses() || (s.other_buttons & core::kPadB) ||
            hand_uses_[i] == core::HandUse::Strap || hand_uses_[i] == core::HandUse::Busy ||
            !focused_ || armed_ || on_zipline_ || on_rope_ || on_ladder_ ||
            vehicle_.value_or(false) || head_.id.empty() || arms_.id.empty() ||
            s.centred || stance_.degrees() != s.before ||
            !(curl.grip >= 0 && curl.grip <= 1 && curl.index >= 0 && curl.index <= 1)) {
            motion_[i] = {};
            continue;
        }
        motion_[i].Sample(s.now, s.physical[i], motion_[i].Closed(std::max(curl.grip, curl.index)), s.located, s.eyes_before_turn.position,
                          core::ThrowMotion::Velocity::AtOpening);
        s.grips.swings[i] = motion_[i].Pending(s.now);
    }
    s.same_tracking = s.grips.losses == losses_;
    s.same_right = s.grips.losses[1] == losses_[1];
    losses_ = s.grips.losses;
}

void BodyFeed::PressStraps(Step& s) {
    // The current reply can have a gun out or cargo near a hand that was free when the gesture began.
    if ((s.braced || s.caught_straps || moves_.steadies) && (s.duplicate || core::StrapsClear(s.arms))) {
        const unsigned steadies = s.braced ? 3u : moves_.steadies;
        if (steadies & 1) s.pad.keys.left_trigger = 255;
        if (steadies & 2) s.pad.keys.right_trigger = 255;
        for (std::size_t i = 0; i < walking_ticks_.size(); ++i)
            if (s.caught_straps & (1u << i)) walking_ticks_[i] = core::StrongerTick(walking_ticks_[i], core::Tick{.35f, 25});
    } else s.braced = false;
    if (s.duplicate) return;
    backpack_ = core::BackpackOn(s.arms) && !on_ladder_ && !on_rope_ && !on_zipline_ && InWorld() && !held_;
    hand_uses_ = core::HandUses(s.arms);
    at_straps_ = core::AtStraps(s.arms);
    for (std::size_t i = 0; i < straps_.size(); ++i) {
        straps_[i].Check(backpack_ ? hand_uses_[i] : core::HandUse::Unknown);
        if (!straps_[i].Requested()) continue;
        auto& trigger = i ? s.pad.keys.right_trigger : s.pad.keys.left_trigger;
        trigger = 255;
    }
}

void BodyFeed::FollowHands(const Step& s) {
    const auto located = s.frame.display_time ? static_cast<std::uint64_t>(s.frame.display_time) / 1'000'000 : s.now;
    const bool calm = sooner_hands_ && InWorld() && !held_ && vehicle_ == false && !on_ladder_ && !on_rope_ && !on_zipline_ &&
                      !ledge_pull_.holding() && !seating_ && !reload_.Carrying(located) && !placement_.owns_triggers() && !Aims(requests_) &&
                      !(armed_ && (requests_ & core::gun::kFireRequest));
    const auto views = ToEyes(s.frame.views);
    const core::Pose eyes{views.left.orientation, (views.left.position + views.right.position) * .5f};
    for (const auto hand : kHands) {
        const auto side = static_cast<std::size_t>(hand);
        const auto& grip = s.controllers.pose[hand].grip;
        const bool there = s.controllers.focused && grip.valid && grip.tracked && Tracked(s.frame, true);
        hand_leads_[side].Follow(static_cast<double>(s.frame.display_time) * 1e-9, s.frame.ReferenceEpoch(),
                                 there ? std::optional(grip.pose.position) : std::nullopt, picture_age_,
                                 there && calm && Reaches(side) ? core::LeadShare(eyes, grip.pose.position) : 0);
    }
}

bool BodyFeed::Aims(unsigned requests) const {
    return (armed_ || grenade_) && (sight_ || aiming_ || grenade_grip_.Throwing() || (requests & core::gun::kAimRequest));
}

// A hand that only moves: with nothing of the game in it but a gun that does not aim.
bool BodyFeed::Reaches(std::size_t side) const {
    const auto use = hand_uses_[side];
    return use == core::HandUse::Unknown || use == core::HandUse::Free || (use == core::HandUse::Busy && armed_ && side);
}

// Both hands and the aim as the game is to draw them.
void BodyFeed::LeadHands(const Step& s, core::GripSample& drawn) const {
    const auto lead = [&](std::optional<core::Pose>& sent, Hand hand, const core::Pose& pose) {
        if (core::Length(hand_leads_[static_cast<std::size_t>(hand)].ahead()) == 0) return;
        if (const auto at = sent ? grip_center_.Relative(Ahead(hand, pose)) : std::nullopt) sent = stance_.OverTheBody(*at);
    };
    lead(drawn.grips[0], Hand::Left, s.controllers.pose.left.grip.pose);
    lead(drawn.grips[1], Hand::Right, s.controllers.pose.right.grip.pose);
    if (!TriggerLadder()) lead(drawn.aim_right, Hand::Right, s.controllers.pose.right.aim.pose);
}

// The game's side hears once of each swing with a crate, as of a fist, and says for a while whether it has touched somebody.
void BodyFeed::FeelCrate(const Step& s) {
    constexpr std::uint64_t kCrateMs = 600;
    const bool swung = s.cargo_requested && !crate_swung_;
    crate_swung_ = s.cargo_requested;
    if (swung) crate_at_ = s.located;
    if (!crate_at_) return;
    fist_strike_.Feels(core::ReadFists(ask_(swung ? core::FistRequest(strike_piece_->side, true) : core::FistRequest())));
    if (s.located - crate_at_ > kCrateMs) crate_at_ = 0;
}

void BodyFeed::PressStrikes(Step& s) {
    if (s.runs && !s.braced) OpenRunningHands(s);
    const bool fist = fist_strike_.Apply(s.located, s.punch, core::BareHands(s.arms), unstable_, s.pad.keys);
    if (fist_strike_.Holds(s.located)) s.pad.sticks.left = {};
    s.cargo_requested = s.cargo_attack && core::StrikeCargo(s.arms) == strike_piece_;
    if (fist || s.cargo_requested) {
        s.pad.keys.buttons |= core::kPadB;
        ask_(std::string(core::kFistButton));
    }
    if (!s.repeated) FeelCrate(s);
    if (s.recall && core::BareHands(s.arms)) s.pad.keys.buttons |= core::kPadRight;
    else if (s.recall && moves_.holster.Away(s.located) && s.hands.curls[1].grip >= .6f) hip_.Wait(s.located);
    else if (s.recall && !s.duplicate) hip_.Cancel();
}

}  // namespace xr
