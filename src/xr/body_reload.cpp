// The magazine from the hip to the gun, from the lift to the game's own reload.
#include "core/body_request.h"
#include "core/gun_events.h"
#include "xr/body_step.h"
#include "xr/motion_log.h"

namespace xr {

static constexpr std::uint64_t kReloadReplyMs = 250;

// Whether both controllers answer and the left one really reports its grip.
static bool Gripping(const PerHand<HandInput>& input) {
    return input.left.active && input.right.active && !input.left.squeeze_inactive && input.left.lost_pressure <= .4f;
}

// With its own magazine out or its bolt open the gun cannot fire, so a finger on the trigger does not end the reload.
static core::GripSample ReloadHands(core::GripSample hands, bool fires) {
    if (!fires) hands.curls[1].index = 0;
    return hands;
}

// What the magazine in the hand needs before any gesture is read, and whether one may be read at all.
void BodyFeed::HoldMagazine(Step& s) {
    s.awaiting_reload = reload_reply_.weapon && s.located >= reload_reply_.sent &&
                        s.located - reload_reply_.sent <= kReloadReplyMs;
    s.reload_guard = reload_.GuardTrigger(s.located) || s.awaiting_reload;
    const bool left_closed = s.controllers.input.left.active && s.controllers.input.left.squeeze >= .6f;
    s.left_pressed = !std::exchange(left_closed_, left_closed) && left_closed;
    // The poses are those of the room, so a turn, a crouch or a button leaves a magazine in the closed hand. Only a menu takes it.
    s.carrying = armed_ && reload_.Carrying(s.located);
    s.undisturbed = s.carrying ? !(s.other_buttons & core::kPadStart) : s.before == stance_.degrees() && !s.other_buttons &&
                                                                          !s.pad.keys.buttons && Idle(s.sticks.right);
    s.hands = {s.now, s.physical, s.grips.curls};
    s.on_foot = vehicle_ == false && !on_zipline_ && !held_ && focused_ && InWorld() && !s.centred;
    // While a hand is out of sight, and in the replies just after, the arms offer no magazine. The one in the hand waits, and
    // the one that the hand has let go at the gun needs that hand no more.
    const auto hands = ReloadHands(s.hands, !Own() || own_->place == core::MagazinePlace::In);
    s.waits = s.carrying && s.undisturbed && s.on_foot && reload_.Wait(s.located, hands, Gripping(s.controllers.input));
    if (const auto* why = reload_.TakeRefusal()) reload_refusal_ = why;
    s.target = magazine_ ? magazine_ : s.carrying ? reload_.Target(s.located) : std::nullopt;
    if (Own() && !s.carrying && (own_->place == core::MagazinePlace::Bolt || !own_->spare)) s.target.reset();
    s.seated = s.carrying && reload_.Seated(s.located);
    s.gestures = s.on_foot && !s.waits && !ledge_pull_.holding() && (s.seated || s.controllers.input.left.active) &&
                 s.controllers.input.right.active &&
                 !arms_.id.empty() && !pad_.id.empty() && s.undisturbed &&
                 (s.grips.losses == losses_ || (s.seated && s.grips.losses[1] == losses_[1])) &&
                 s.eyes_before_turn.rotation && s.eyes_before_turn.position;
}

void BodyFeed::LiftMagazine(Step& s) {
    if (!s.gestures) {
        if (s.left_pressed && armed_) reload_refusal_ = s.grips.losses != losses_ ? "tracking_lost" : "controls_busy";
        // The headset often loses a hand for a moment down at the hip. That alone must not forget the open grip.
        if (s.grips.losses != losses_ && InWorld() && !held_ && focused_ && !s.centred && !s.waits) reload_.Lose();
        else if (!s.waits) reload_ = {};
        return;
    }
    const core::Pose tracked{*s.eyes_before_turn.rotation, *s.eyes_before_turn.position};
    if (armed_ && s.target && (s.seated || (!s.controllers.input.left.trigger_inactive && s.controllers.input.left.lost_pressure <= .4f)) &&
        !s.controllers.input.right.trigger_inactive && s.controllers.input.right.lost_pressure <= .4f) {
        const auto hands = ReloadHands(s.hands, !Own() || own_->place == core::MagazinePlace::In);
        s.reload = reload_.Press(s.located, *s.target, tracked, hands, !s.controllers.input.left.squeeze_inactive,
                                 aiming_, Idle(s.sticks.left) && !Own(), sight_ || !gun_.id || Own(),
                                 magazine_.has_value(), physical_reload_);
        if (const auto* why = reload_.TakeRefusal()) reload_refusal_ = why;
    } else {
        if (s.left_pressed || reload_.Carrying(s.located)) reload_refusal_ = !armed_ ? "no_gun" : !s.target ? "gun_not_ready" : "input_lost";
        reload_ = {};
    }
}

void BodyFeed::GuardGun(Step& s) {
    if (!s.duplicate && core::ReadyFirearm(s.arms)) {
        const auto before = std::exchange(own_, core::OwnMagazineOf(s.arms));
        if (own_ && before && own_->place != before->place) FeelOwnMagazine(before->place, s.located);
    }
    if (s.reload_guard && gun_.id && s.vehicle == false && InWorld()) {
        gun_.pull = Pull::Blocked;  // even a held trigger needs a fresh release after a committed stroke
        s.pad.keys.right_trigger = 0;
    }
    if (gun_.id && s.vehicle == false && InWorld() && !Own() &&
        (reload_.WantsAim(s.located) || s.awaiting_reload)) s.pad.keys.left_trigger = 255;
    // Reloading by hand: B lets the magazine fall and never reaches the game, which would put the next one in by itself.
    // The gun decides, not the magazine offered now: a lost left hand or a burst takes the offer away and leaves the gun.
    // A revolver has none: there B is the game's own reload, which leaves a full one alone.
    const bool eject = manual_reload_ && hand_fed_ && !drum_ && s.vehicle == false && InWorld() && !held_ && (s.pad.keys.buttons & core::kPadB);
    if (eject) s.pad.keys.buttons &= static_cast<std::uint16_t>(~core::kPadB);
    // He presses B again and again. For a second after a magazine went in, or after a press that did something, the next ones
    // leave the magazine where it is.
    constexpr std::uint64_t kHandledMs = 1000;
    const auto& motion = reload_.motion();
    if (motion.seat) handled_ = std::max(handled_.value_or(0), motion.seat);
    const bool pressed = eject && !std::exchange(ejecting_, true);
    const bool drops = pressed && (!handled_ || s.located - *handled_ > kHandledMs);
    if (Own()) {
        GuardOwnMagazine(s, pressed, drops);
    } else if (drops && refilled_) {
        handled_ = emptied_ = s.located;
        refilled_ = false;
        unloaded_ = true;
        if (!core::DropsItsOwn(s.arms)) dropped_ = core::MagazineMotion{.pickup = s.located, .drop = s.located, .seat = 1};
        reload_confirmed_ = {.32f, 25};
    }
    if (!(s.physical_keys.buttons & core::kPadB)) ejecting_ = false;
    if (motion.seat || s.arms.find("\"reloading\": true") != s.arms.npos) refilled_ = true, unloaded_ = false;
    else if (motion.drop && motion.drop != emptied_ && refilled_) emptied_ = motion.drop, refilled_ = false;
    if (unloaded_ && hand_fed_ && !drum_ && gun_.id && s.vehicle == false && InWorld()) {
        gun_.pull = Pull::Blocked;
        s.pad.keys.right_trigger = 0;
    }
}

void BodyFeed::RequestReload(Step& s) {
    if (Own()) {  // the game loads the gun when the magazine is in, with no reload of its own
        s.reload = false;
        return;
    }
    if (!s.reload || !s.target || !reload_.request_deadline()) return;
    // For a seated magazine the gun is enough. The offer needs the left hand, which may be out of sight by now.
    const auto gun = reload_.motion().seat && s.target->long_gun ? core::ReadyFirearm(s.arms) : std::nullopt;
    s.reload_requested = core::AimedFirearm(s.arms, reload_.Pumped() || reload_.motion().seat) == s.target || (gun && gun->id == s.target->id);
    if (s.reload_requested) s.pad.keys.buttons |= core::kPadB;
    else if (!s.duplicate) {
        reload_ = {};  // no retry after the game refused this release
        reload_refusal_ = "game_not_ready";
    }
    if (s.reload_requested) reload_refusal_ = "none";
}

void BodyFeed::ShowMagazines(Step& s, const std::optional<core::ReloadTarget>& previous_gun) {
    // The gesture is recognised before stance adjustment. Draw with the poses of this accepted XR sample, where the hands are drawn.
    const auto left = Ahead(Hand::Left, s.controllers.pose.left.grip.pose), right = Ahead(Hand::Right, s.controllers.pose.right.grip.pose);
    const bool armed_view = current_grip_ && s.physical[0] && s.vehicle == false && !on_zipline_ && s.weapon == true && !s.reload_hand_busy &&
                      InWorld() && !held_ && !s.centred && s.same_tracking && !s.controllers.input.left.menu &&
                      (s.carrying || s.before == stance_.degrees());
    const bool show = armed_view && core::Aiming(s.arms) == false;
    if (drum_) seating_.reset();
    else if (show && magazine_ && magazine_ == previous_gun && reload_.motion().pickup) {
        magazines_ = reload_.Show(left, right);
        auto drawn = reload_.motion();
        // Another empty already fell for this same reload, or the game is about to drop the gun's own.
        if (Own() || core::DropsItsOwn(s.arms) || drawn.drop != emptied_) {
            drawn.drop = 0;
            magazines_.empty.reset();
        }
        // The drawn one stands in until the game has put its own into the hand.
        if (Own() && !own_->drawn && (own_->place == core::MagazinePlace::Hand || reload_.motion().seat)) magazines_ = {};
        if (s.reload_requested && (requests_ & core::gun::kReloadRequest) && reload_.motion().seat)
            seating_ = Seating{drawn, *magazine_, s.located};
        else seating_.reset();
    } else if (show && seating_ && s.located > seating_->last && s.located - seating_->last <= 80 &&
               core::UnreadyFirearm(s.arms) == seating_->target.id && s.arms.find("\"reloading\": true") != s.arms.npos) {
        seating_->last = s.located;
        magazines_ = seating_->motion.Sample(s.located, seating_->target.long_gun, left, core::MagazineGuide(right, seating_->target.rear));
        if (!magazines_.pickup) seating_.reset();
    } else seating_.reset();
}

void BodyFeed::ConfirmReload(Step& s) {
    if (!reload_reply_.weapon) return;
    // The arm probe reports reloading only for the same native entity it last observed ready.
    // This confirms entry into the native action, without claiming that ammunition changed.
    const auto seen = core::UnreadyFirearm(s.arms);
    const bool available = focused_ && !held_ && InWorld() && s.vehicle == false && !on_zipline_ && !s.centred &&
                           s.same_tracking && s.physical[0] && s.physical[1] && !s.controllers.input.left.menu &&
                           !s.controllers.input.left.squeeze_inactive && !s.controllers.input.left.trigger_inactive &&
                           !s.controllers.input.right.trigger_inactive && s.controllers.input.left.lost_pressure <= .4f &&
                           s.controllers.input.right.lost_pressure <= .4f && s.before == stance_.degrees();
    if (s.located > reload_reply_.sent && s.located - reload_reply_.sent > kReloadReplyMs) reload_refusal_ = "game_did_not_reload";
    if (!available || (seen && *seen != reload_reply_.weapon) || s.located < reload_reply_.sent ||
        s.located - reload_reply_.sent > kReloadReplyMs || s.weapon == false) reload_reply_.weapon = 0;
    else if (!s.duplicate && current_grip_ && seen == reload_reply_.weapon && s.arms.find("\"reloading\": true") != s.arms.npos) {
        reload_confirmed_ = {.68f, 32}; MarkMotion(motion::Gesture::Reload, motion::Outcome::Confirmed);
        reload_reply_.weapon = 0;
    }
}

}  // namespace xr
