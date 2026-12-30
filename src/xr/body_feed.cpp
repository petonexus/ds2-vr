#include "xr/body_feed.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/body_request.h"
#include "core/floor_reach.h"
#include "core/gun_events.h"
#include "core/ideas.h"
#include "xr/body_step.h"
#include "xr/motion_log.h"

namespace xr {

unsigned GunButtons(const ControllerFrame& frame) {
    if (!frame.focused) return 0;
    const auto& right = frame.pose.right.grip;
    unsigned bits = core::gun::kFocused;
    if (right.valid && right.tracked) bits |= core::gun::kTracked;
    const auto read = [&](const HandInput& hand, unsigned trigger, unsigned grip) {
        if (!hand.HasInput()) return;
        if (!hand.trigger_inactive && hand.trigger >= 30.5f / 255) bits |= trigger;
        if (!hand.squeeze_inactive && hand.squeeze > .6f) bits |= grip;
    };
    read(frame.input.left, core::gun::kLeftTrigger, core::gun::kLeftGrip);
    read(frame.input.right, core::gun::kRightTrigger, core::gun::kRightGrip);
    return bits;
}

unsigned BodyFeed::gun_requests() const {
    return requests_ | (sight() ? core::gun::kSight : 0u) | (gun_.id ? core::gun::kFirearm : 0u);
}

std::string BodyFeed::Take(Lease& lease, std::uint64_t now) {
    const auto reply = ask_(std::string(lease.command) + " begin " + std::to_string((std::min)(until_ - now, kLeaseMs)));
    if (const auto id = core::LeaseId(reply)) lease.id = std::to_string(id);
    return reply;
}

// Sends one sample and gives the reply. A lease that the game has ended is let go, to be asked for again.
std::string BodyFeed::Give(Lease& lease, const std::string& request) {
    auto reply = ask_(request);
    if (reply.find("\"expired\": true") != std::string::npos) lease.id.clear();
    return reply;
}

bool BodyFeed::Begin(std::uint64_t now, std::uint64_t duration_ms, std::string& why, bool first_person) {
    climb_.Interrupt();
    rope_climb_.Interrupt();
    ladder_.Interrupt();
    on_ladder_ = on_rope_ = vertical_rope_ = false;
    ClearWalkingHands();
    until_ = now + duration_ms;
    retry_ = now;
    returning_at_ = retake_at_ = 0;
    checking_.clear();
    const auto reply = Take(pad_, now);
    if (pad_.id.empty()) {
        why = reply;
        return false;
    }
    const bool owned = ask_("viewpoint status").find("\"owned\": true") != std::string::npos;
    first_person_ = first_person || owned;
    first_person_since_ = owned ? now - std::min(now, kBlendMs) : 0;
    return true;
}

void BodyFeed::InterruptGun() {
    magazines_ = spare_ = {};
    reload_reply_ = {};
    reload_confirmed_ = {};
    seating_.reset();
    sight_ = false;
    gun_ = GunControl{gun_.id};  // cancel the pull, keep its owner until the hands report again
    charge_ = {};
    grenade_grip_.Reset();
    grenade_away_ = grenade_back_ = false;
    hand_emptied_.reset();
    magazine_.reset();
    reload_ = {};
    own_.reset();
    bolt_.Reset();
}

void BodyFeed::AimRight(const std::string& arms, const HandInput& right, bool tracked, bool paused, bool duplicate, core::PadSample& pad,
                        bool support_released) {
    if (menu_ != core::MenuStick::Analog) {
        InterruptGun();
        return;  // the page gets its own triggers, never a simulated support grip
    }
    if (duplicate && grenade_) { pad.keys.right_trigger = 0; return; }
    const auto firearm = core::ReadyFirearm(arms);
    const auto grenade = core::ReadyGrenade(arms);
    const bool empty_scope = arms.find("\"scope_empty\": true") != arms.npos;
    if (!duplicate) {
        constexpr std::uint64_t kUnreadyMs = 400;  // longer than any frame without the hand
        if (!core::UnreadyFirearm(arms)) unready_since_.reset();
        else if (!unready_since_) unready_since_ = pad.time;
        gun_lowered_ = empty_scope || arms.find("\"reloading\": true") != arms.npos || (unready_since_ && pad.time - *unready_since_ >= kUnreadyMs);
        const bool back = core::GrenadeBack(arms);
        if (back && !grenade_back_) walking_ticks_[1] = {.5f, 40};
        grenade_back_ = back;
        grenade_away_ = core::GrenadeAway(arms);
    }
    auto& keys = pad.keys;
    constexpr int kReleased = 16, kPressed = 30;
    const bool leased = focused_ && !held_ && head_taken() && !arms_.id.empty() && !pad_.id.empty();
    const bool active = leased && tracked && right.active, thrown = leased && grenade_grip_.Throwing();
    const bool follows = grenade_grip_.Follow(pad.time, leased && right.active && !paused && !right.trigger_inactive, tracked);
    if (grenade) {
        sight_ = false; gun_ = {};
        if (grenade_away_ && !thrown) {
            // Nothing is in the hand to aim or to throw. It let go by opening, so once closed it holds the weapon that comes back.
            grenade_ = grenade;
            grenade_grip_.Reset();
            hand_emptied_ = Emptied{pad.time, true};
            keys.left_trigger = keys.right_trigger = 0;
            return;
        }
        if (grenade_ != grenade || core::GrenadeChanged(arms) || !(follows || thrown)) grenade_grip_.Reset();
        if (immersive_grenades_ && follows && hand_emptied_ && hand_emptied_->opened) grenade_grip_.Regrip();
        hand_emptied_.reset();
        grenade_ = grenade;
        grenade_grip_.Apply(arms, right, follows, immersive_grenades_, pad);
        if (grenade_grip_.TakePinClick()) walking_ticks_[0] = core::StrongerTick(walking_ticks_[0], {.5f, 28});
        return;
    }
    if (grenade_ && !firearm && !core::UnreadyFirearm(arms) && core::Armed(arms) != false && core::InVehicle(arms) != true) {
        sight_ = false;
        if (thrown) { grenade_grip_.Continue(pad); return; }  // the hand has let go, so a lost pose or late reply is no cancel
        if (follows && !tracked && !duplicate) { grenade_grip_.Pause(right, immersive_grenades_, pad); return; }
        grenade_grip_.Reset();
        if (duplicate || !active || paused || keys.right_trigger > kReleased) {
            keys.right_trigger = 0;
            return;
        }
    }
    if (grenade_) hand_emptied_ = Emptied{pad.time, false};
    grenade_.reset();
    grenade_grip_.Reset();
    if (hand_emptied_) {
        // The next grenade came 0.8 to 1.2 s after the last in his session. Anything else in the hand has the grip for itself.
        constexpr std::uint64_t kNextMs = 3000;
        const bool other = firearm || core::UnreadyFirearm(arms) || core::InVehicle(arms) == true || paused;
        if (other || !leased || !right.active || right.squeeze_inactive || pad.time - hand_emptied_->since > kNextMs) hand_emptied_.reset();
        else if (right.squeeze <= .4f) hand_emptied_->opened = true;
    }
    if (active && duplicate && gun_.id && gun_.last == pad.time) {
        // This tick already has its native sight. Advance no queued pull, but still honour a release or lost binding.
        if (right.trigger_inactive || (gun_.pull == Pull::Waiting && keys.right_trigger <= kReleased)) gun_.pull = Pull::Blocked;
        if (gun_.pull == Pull::Waiting || gun_.pull == Pull::Blocked) keys.right_trigger = 0;
        if (right.squeeze_inactive) gun_.grip_open = gun_.grip_held = false;
        return;
    }
    if (!firearm || !active) {
        sight_ = false;
        const auto unready = core::UnreadyFirearm(arms);
        if (unready && head_taken()) gun_ = GunControl{unready};
        // A panel can freeze fingers around cargo. Never pass that frozen pressure to a firearm.
        // An unreadable player action can report weapon=false without an action. It cannot confirm a holster.
        const auto riding = core::InVehicle(arms);
        const bool on_gun = (firearm || gun_.id) && riding != true && (!riding || core::Armed(arms) != false);
        if (held_ && on_gun) {
            if (firearm) gun_.id = firearm->id;
            keys.left_trigger = keys.right_trigger = 0;
            return;
        }
        // Even after the first shot, losing the hand must not transfer a held trigger to the camera.
        if (on_gun && (keys.right_trigger > kReleased || unready) && head_taken()) {
            gun_.pull = Pull::Blocked;
            gun_.grip_open = gun_.grip_held = false;
            keys.right_trigger = 0;
        } else gun_ = {};
        return;
    }
    sight_ = firearm->sight;
    const auto now = pad.time;
    if (gun_.id != firearm->id || now < gun_.last || now - gun_.last >= core::PadLease::sample_lifetime) gun_ = {};
    gun_.id = firearm->id;
    gun_.last = now;
    if (right.squeeze_inactive) gun_.grip_open = false;
    else if (right.squeeze <= .4f) gun_.grip_open = true;
    const bool releasing_grip = gun_.grip_held && !right.squeeze_inactive && right.squeeze >= 0 && right.squeeze <= .4f;
    gun_.grip_held = gun_.grip_open && right.squeeze > (gun_.grip_held ? .4f : .6f);
    if (gun_.grip_held) keys.left_trigger = 255;
    // Pass through the real pressure once, while still held, after a short steady aim.
    constexpr std::uint64_t kSettleMs = 120, kGiveUpMs = 600;
    if (right.trigger_inactive) gun_.pull = Pull::Blocked;
    else if (keys.right_trigger <= kReleased) gun_.pull = Pull::Open;
    else if (gun_.pull == Pull::Open && keys.right_trigger > kPressed) {
        gun_.pull = keys.left_trigger > kPressed ? Pull::Native : (sight_ ? Pull::Assisted : Pull::Waiting);
        gun_.started = now;
        gun_.aimed = 0;
    }
    // Transferring support can leave a gap while the other hand reaches the gun.
    // A confirmed sight and the same held trigger already qualify for one-handed aim.
    // Keep that sight until release without sending another trigger edge.
    if (gun_.pull == Pull::Native && (releasing_grip || support_released) && sight_ && keys.right_trigger > kPressed &&
        keys.left_trigger <= kReleased) gun_.pull = Pull::Assisted;
    if (gun_.pull == Pull::Waiting) {
        if (!sight_) gun_.aimed = 0;
        else if (!gun_.aimed) gun_.aimed = now;
        if (now - gun_.started >= kGiveUpMs) gun_.pull = Pull::Blocked;
        else if (gun_.aimed && now - gun_.aimed >= kSettleMs) gun_.pull = Pull::Assisted;
    }
    if (empty_scope) {  // it comes down by itself, and with a magazine in it the aim needs a new squeeze
        gun_.grip_open = gun_.grip_held = false;
        if (gun_.pull == Pull::Waiting || gun_.pull == Pull::Assisted) gun_.pull = Pull::Blocked;
        keys.left_trigger = 0;
    } else if (gun_.pull == Pull::Waiting || gun_.pull == Pull::Assisted) keys.left_trigger = 255;
    if (gun_.pull == Pull::Waiting || gun_.pull == Pull::Blocked) keys.right_trigger = 0;
}

void BodyFeed::HoldCharge(Step& s, const HandInput& right) {
    if (!InWorld() || s.vehicle == true || s.weapon == false) {
        charge_ = {};
        return;
    }
    const auto finger = focused_ && right.active && !right.trigger_inactive ? std::optional(right.trigger) : std::nullopt;
    if (charge_.Apply(s.now, core::ReadyFirearm(s.arms), finger, focused_ && !held_, s.pad.keys)) gun_.pull = Pull::Blocked;
}

bool BodyFeed::Send(const StereoFrame& frame, const ControllerFrame& controllers, bool allow_turn, bool cargo_list) {
    Step s{frame, controllers, controllers.input.right, frame.view_tick};
    deeds_.doing = 0;
    if (!Read(s, allow_turn)) return false;
    PullLedge(s);
    PullStraps(s);
    RaiseArms(s);
    HoldMagazine(s);
    Run(s);
    Move(s, cargo_list);
    PressRun(s);
    TouchWatchOnScreen(s);
    Strike(s);
    NoteStrokes(s);
    LiftMagazine(s);
    Swing(s);
    TakeLeases(s);
    Plan(s);
    if (!s.defer) SendPad(s);
    SendArms(s);
    RideZipline(s);
    ReadRide(s);
    Climb(s);
    Drive(s);
    if (!s.duplicate && core::InVehicle(s.arms)) board_ = core::BoardRide(s.arms);  // a reply that says nothing does not end the ride
    // Also record an open trigger at draw, even if the neutral pad has already gone out.
    if (s.defer || s.weapon == true) Press(s);
    Remember(s);
    NoteDeeds(s);
    return SendHead(s);
}

// The controllers and poses of this frame, as the room has them and then as the body has them. False when none of it counts.
bool BodyFeed::Read(Step& s, bool allow_turn) {
    FollowHands(s);
    walking_ticks_ = {};
    current_grip_ = false;
    s.in_hand = std::exchange(magazines_, {});
    spare_ = {};
    reload_confirmed_ = bolt_answer_ = {};
    if (std::exchange(skip_calibration_frame_, false)) {
        board_lean_.Interrupt();
        requests_ = 0;
        return false;
    }
    s.previous_warning = unstable_;
    unstable_ = false;
    s.previous_requests = requests_;
    requests_ = 0;
    // Keep both centres running while a lease is away, so the player stays where they were.
    const auto eyes = ToEyes(s.frame.views);
    s.head = SampleHeadFrame(head_center_, s.frame, s.controllers.focused, eyes);
    s.grips = SampleGripFrame(grip_center_, s.frame, s.controllers, eyes);
    if (s.now >= until_) {
        sight_ = false;
        return false;
    }
    // The display clock distinguishes poses even when the game clock repeats.
    s.located = s.frame.display_time ? static_cast<std::uint64_t>(s.frame.display_time) / 1'000'000 : s.now;
    s.pad = PadFromFrame(s.now, s.controllers);
    const auto left_stick = s.pad.sticks.left;
    focused_ = s.controllers.focused;
    // On foot. In a ride each click has its own use at once.
    const auto click = [](const HandInput& hand, core::PadButton button) { return hand.HasInput() && !hand.click_inactive ? button : 0; };
    const bool on_foot = focused_ && !held_ && menu_ == core::MenuStick::Analog && vehicle_ != true && !on_zipline_ && !zipline_grips_;
    chord_.Follow(on_foot && InWorld(),
                  static_cast<std::uint16_t>(click(s.controllers.input.left, core::kPadLeftStick) | click(s.controllers.input.right, core::kPadRightStick)), s.pad, on_foot, apart_, apart_share_);
    apart_tick_ = core::StrongerTick(apart_tick_, apart_pulse_.Follow(chord_.held(), chord_.purpose(), apart_share_));
    buttons_.Controllers(BoundFaces(s.controllers), s.controllers.input.right.HasInput());
    // Before the walk and the turn read the sticks: the right hand at its ear does not turn.
    auto ear_grips = s.grips.grips;
    const auto bound = [&](Hand side) {
        const auto& hand = s.controllers.input[side];
        const auto source = static_cast<std::size_t>(s.controllers.StickHand(side));
        // Losing the other stick's pose must not turn a visor tap into a dismount.
        // The left ear still requires a tracked left hand and live actions.
        const bool visor = side == Hand::Left && ride_visor() != RideVisor::Hidden;
        return hand.HasInput() && !hand.stick_inactive && (s.grips.grips[source] || visor) &&
               std::isfinite(hand.stick_x) && std::isfinite(hand.stick_y);
    };
    if (!bound(Hand::Left)) ear_grips[0].reset();
    const auto& grip = s.controllers.input.left;
    ears_.Update(s.head.rotation && s.head.position ? std::optional(core::Pose{*s.head.rotation, *s.head.position}) : std::nullopt,
                 ear_grips, s.pad, focused_ && !held_ ? menu_ : core::MenuStick::Analog, focused_ && !held_ && InWorld(),
                 EarSqueeze(s), ear_grips[1] && bound(Hand::Right),
                 focused_ && grip.active && !grip.squeeze_inactive && grip.squeeze >= 0 && grip.squeeze <= 1);
    if (ears_.has_squeeze()) {
        s.pad.keys.buttons &= static_cast<std::uint16_t>(~core::kPadLeftShoulder);
        s.grips.curls[0].grip = 0;
    }
    ReadRideMark(s);
    if (compass_.holds) s.pad.keys.right_trigger = 0;
    GrabMap(s);
    s.physical = s.grips.grips;
    s.points = s.grips.aim_right;
    s.eyes_before_turn = s.head;
    s.sticks = s.pad.sticks;
    s.physical_keys = s.pad.keys;
    // Both a menu and a zipline use the native face buttons. Explicitly
    // separate those two contexts even though neither uses on-foot remaps.
    if (on_zipline_ && !InWorld()) {
        buttons_.Enter(false, s.physical_keys);
        on_zipline_ = false;
    }
    if (!InWorld() && zipline_grips_) {
        if (zipline_grips_ & 1) s.pad.keys.buttons &= static_cast<std::uint16_t>(~core::kPadLeftShoulder);
        if (zipline_grips_ & 2) s.pad.keys.buttons &= static_cast<std::uint16_t>(~core::kPadRightShoulder);
    }
    s.physical_pedals = {s.physical_keys.left_trigger, s.physical_keys.right_trigger};
    for (const auto hand : kHands) {
        const auto i = static_cast<std::size_t>(hand);
        const auto& input = s.controllers.input[hand];
        s.pedal_tracked[i] = focused_ && s.eyes_before_turn.position && s.physical[i] && input.active && !input.trigger_inactive;
        s.check_pedals |= s.physical_pedals[i] && (!s.pedal_tracked[i] || vehicle_pedal_blocked_[i]);
    }
    s.other_buttons = s.pad.keys.buttons & ~(core::kPadLeftShoulder | core::kPadRightShoulder);
    s.before = stance_.degrees();
    s.repeated = s.now == last_;
    s.centred = head_center_.centred() != centred_;
    if (s.centred) board_lean_ = {};
    // A direction consumed by a menu is not a physical return to centre.
    s.board_gestures = allow_turn;
    s.board_controls = bound(Hand::Left) && !s.grips.paused && s.sticks.left == left_stick;
    s.bound = bound(Hand::Right) && !s.thumb.stick_click && !s.controllers.input.left.menu;
    if (focused_ && s.bound) {
        if (std::hypot(s.thumb.stick_x, s.thumb.stick_y) <= .3f) placement_down_ = false;
        else if (InWorld() && s.thumb.stick_y < -.3f && placement_.preparing(s.physical_keys.left_trigger)) placement_down_ = true;
    }
    // Hold only the down direction out of crouch. A room-scale crouch and the preview's triggers still work.
    if (InWorld() && placement_down_ && s.pad.sticks.right.y < 0) s.pad.sticks.right.y = 0;
    const auto stood = stance_.OverTheBody({}).position;
    Stand(s.head, s.grips, s.pad, s.controllers.input.left.active && s.thumb.active, allow_turn && s.bound, s.frame.display_time);
    // A turn takes a leaning player's hands around the body. That is no movement of the hand on the lever.
    lever_.Shift(stance_.OverTheBody({}).position - stood);
    lever_.Turn(stance_.degrees() - s.before, s.now);
    s.raw_vehicle_stick = vehicle_ == true && !wheel_confirmed_ && InWorld() && s.sticks.left != core::PadStick{};
    return true;
}

// The left Grip as the ear may have it: nothing from a hand that holds on to something.
std::optional<float> BodyFeed::EarSqueeze(const Step& s) const {
    const auto& left = s.controllers.input.left;
    const auto use = hand_uses_[0];
    if (use == core::HandUse::Cargo || use == core::HandUse::Strap || straps_[0].Uses() || on_ladder_ ||
        on_rope_ || on_zipline_ || ledge_pull_.holding() || reload_.Carrying(s.located)) return {};
    return left.squeeze;
}

// Whether the pad waits for the reply of the arms, which can still change it.
void BodyFeed::Plan(Step& s) {
    s.triggers = s.pad.keys.left_trigger != s.physical_keys.left_trigger ||
                 s.pad.keys.right_trigger != s.physical_keys.right_trigger;
    s.changed_stick = s.pad.sticks.left != s.sticks.left;
    const bool draw = (s.physical_keys.left_trigger || s.physical_keys.right_trigger) && head_taken() && !arms_.id.empty();
    const bool choice = head_taken() && (on_zipline_ || (s.pad.keys.buttons & kChoiceKeys));
    const bool cab = InWorld() && truck_ && wheel_confirmed_ && vehicle_ == true;
    s.leaving = s.other_buttons & (core::kPadX | core::kPadStart);  // the other buttons are for a hand that drives
    s.cab_hand = cab && !held_ && !s.centred && !s.leaving && focused_ && !pad_.id.empty();  // seen or not
    s.cab_controls = s.cab_hand && s.same_tracking && s.eyes_before_turn.position;
    s.bar_hands = InWorld() && motorcycle_ && wheel_confirmed_ && vehicle_ == true && !held_ && !s.centred && !s.leaving && focused_ && !pad_.id.empty();
    s.bar_controls = s.bar_hands && s.same_tracking && s.eyes_before_turn.position;
    s.defer = compass_.offer || compass_.holds || s.ride_mark || (cab && (s.thumb.squeeze > .20f || lever_.Holding())) ||
              choice || on_ladder_ || on_rope_ || ladder_top_.Going(s.located) ||
              s.strap_in_use || s.guarding || s.moves || s.punch || fist_strike_.Waiting(s.located) || s.cargo_attack || s.reload || s.recall ||
              s.triggers || s.changed_stick || s.raw_vehicle_stick || motorcycle_ || board_ || armed_ || gun_.id || placement_.owns_triggers() || held_ || draw || (head_taken() && s.check_pedals);
}

void BodyFeed::SendPad(Step& s) {
    if (pad_.id.empty()) return;
    const auto reply = Give(pad_, core::PadRequest(pad_.id, s.pad));
    if (!reply.starts_with("{\"ok\": true")) {
        if (s.repeated && !pad_.id.empty()) requests_ = s.previous_requests;
        return;
    }
    if (s.pad.keys.left_trigger > 30) requests_ |= core::gun::kAimRequest;
    if (s.pad.keys.right_trigger > 30) requests_ |= core::gun::kFireRequest;
    if (s.reload_requested) {
        requests_ |= core::gun::kReloadRequest;
        reload_.Sent();
        const auto deadline = reload_.request_deadline();
        if (s.target && deadline && deadline != reload_reply_.deadline)
            reload_reply_ = {deadline, s.located, s.target->id};
    }
    if (s.cargo_requested) pressures_[strike_piece_->side].asked = s.now;
}

void BodyFeed::SendArms(Step& s) {
    s.aiming_hand = InWorld() && !s.centred && s.same_tracking && !held_ && !s.grips.paused;
    if (!s.aiming_hand) s.grips.aim_right.reset();
    const auto own = s.grips.aim_right;
    if (!grenade_ && s.physical_keys.left_trigger <= 30) s.grips.aim_right.reset();
    if (TriggerLadder()) AimLadder(s);
    else {
        AimWithBoth(s, own);
        KeepPlantAim(s);
    }
    if (immersive_grenades_ && grenade_) {
        const auto& left = s.controllers.input.left;
        const bool was_pulling = grenade_grip_.HoldsPin();
        std::optional<core::GrenadePin::Hand> pull;
        if (s.physical[0] && s.same_tracking && !s.grips.paused && !wheel_open_ && !left.menu && left.active &&
            !left.squeeze_inactive && !s.strap_in_use && !ears_.has_squeeze() && hand_uses_[0] != core::HandUse::Cargo &&
            !near_cargo_[0] && !cargo_prompt_[0]) pull = core::GrenadePin::Hand{s.physical[0]->position, left.squeeze};
        s.grips.swings[1] = grenade_grip_.Track(s.now, s.located, s.physical[1], s.eyes_before_turn,
            InWorld() && !s.centred && !held_ && !(s.grips.paused & 2u) && focused_ && s.thumb.active && !EdgeTakesOver() &&
            !s.thumb.squeeze_inactive && !s.thumb.trigger_inactive && s.thumb.lost_pressure <= .4f,
            s.same_right && !s.other_buttons && s.before == stance_.degrees(), EdgeOrAim() ? 0 : s.thumb.squeeze, pull);
        if (was_pulling || grenade_grip_.HoldsPin()) {
            s.pad.keys.buttons &= static_cast<std::uint16_t>(~core::kPadLeftShoulder);
            s.grips.curls[0].grip = 0;
            s.grips.swings[0].reset();
        }
    }
    auto drawn = s.grips;
    LeadHands(s, drawn);
    drawn.magazine = armed_ && !drum_ && reload_.Carrying(s.located) && !reload_.Seated(s.located);
    reload_.GuideMagazine(drawn);
    if (!held_ && !s.centred && !s.leaving) {
        lever_.Draw(drawn, s.controllers);
        bars_.Draw(drawn, s.controllers);
        ladder_.Draw(drawn);
        DrawOnLadder(drawn);
    }
    drawn.bars |= ledge_pull_.holding();
    drawn.straps = moves_.straps.holding();
    if (core::Ideas::On(core::Idea::ThumbUp)) drawn.raised = moves_.likes.raised(s.located);
    // Only a space with a floor puts the neutral eyes this high. A hand above its reach does not need to know where the floor is.
    if (const auto& eyes = head_center_.reference(); eyes && eyes->position.y > .5f && eyes->position.y < 2.5f)
        for (const auto& grip : drawn.grips)
            if (grip && eyes->position.y + grip->position.y < core::kFloorReach) drawn.floor = eyes->position.y;
    s.arms = arms_.id.empty() ? std::string{} : Give(arms_, core::ArmsRequest(arms_.id, drawn));
    if (s.arms.starts_with("{\"ok\": true")) {
        current_grip_ = s.grips.grips[1].has_value();
        for (auto& pressure : pressures_) pressure.interrupted = false;
    }
    s.weapon = arms_.id.empty() ? std::optional(false) : core::Armed(s.arms);
    s.reload_hand_busy = core::ReloadHandBusy(s.arms);
    const auto gun = core::ReadyFirearm(s.arms);
    s.hand_spared = reload_.Outlasts(s.located, s.reload_hand_busy) && gun && gun->sight;
    if (s.hand_spared) s.reload_hand_busy = false;
    if (s.reload_hand_busy) {
        MarkStroke(motion::Gesture::Reload, std::exchange(s.reload, false), false, motion::Reason::HandBusy);
        reload_ = {};  // the local stroke ran before the arm reply and may already have queued a cue
        seating_.reset();
        reload_reply_.weapon = 0;
    }
    if (s.weapon == true && (s.arms.find("\"gun_changed\": true,") != std::string::npos || s.arms.ends_with("\"gun_changed\": true}")))
        InterruptGun(), refilled_ = true, unloaded_ = false, handled_.reset();
    if (s.weapon == false) refilled_ = true, unloaded_ = false;
    s.duplicate = s.repeated && !arms_.id.empty() && s.arms.find("\"stale\": true") != std::string::npos;
}

// The pad once the arms have answered: each gesture puts in its own keys, in this order.
void BodyFeed::Press(Step& s) {
    PressRide(s);
    PressStraps(s);
    PressGuard(s);
    Throttle(s);
    JumpBoard(s);
    auto right = s.controllers.input.right;
    QuietEdge(s);  // the triggers of the controllers may be back, as a gun fires with them
    if (EdgeTakesOver()) right.trigger_inactive = right.squeeze_inactive = true;
    if (EdgeOrAim()) right.squeeze = 0;  // an open hand, so that the squeeze still counts once it is known to be the aim
    const auto& left = s.controllers.input.left;
    constexpr auto kAimedPull = core::gun::kAimRequest | core::gun::kFireRequest;
    const bool support_released = (s.previous_requests & kAimedPull) == kAimedPull && aiming_ && current_grip_ &&
                                  core::Aiming(s.arms) == false && !s.duplicate &&
                                  s.vehicle == false && !on_zipline_ && InWorld() && !held_ && !s.centred && s.same_tracking &&
                                  s.grips.grips[0] && !s.grips.paused && left.active && !left.squeeze_inactive &&
                                  left.squeeze >= 0 && left.squeeze <= .4f;
    AimRight(s.arms, right, s.grips.grips[1].has_value(), (s.grips.paused & 2u) != 0, s.duplicate, s.pad, support_released);
    GuardGun(s);
    Spray(s, right);
    const bool tracked_triggers = s.pedal_tracked[0] && s.pedal_tracked[1] && !held_ && !s.grips.paused;
    const auto& aim = s.controllers.pose.right.aim;
    const bool head_aim = placement_.ladder() && ladder_mode_ == core::LadderPlacement::Head;
    const bool source = head_aim ? s.head.rotation.has_value() && s.head.position.has_value() : aim.valid && aim.tracked;
    const bool tool_context = InWorld() && !s.centred && s.same_tracking && source;
    const auto tool = core::BuildTool(s.arms);
    auto placing = s.physical_keys;
    if (!TriggerLadder()) {
        PressPlant(s, placing, tool);
        LayWithBoth(s, placing);
    }
    if (placement_.ladder() && s.duplicate && placing.left_trigger <= PlacementTriggers::kReleased) {
        // A real release can end the old ray between two game ticks. Only a fresh tick can arm a new confirmation.
        placement_.CancelPreview();
    }
    placement_.Apply(s.pad.keys, placing, tool, s.weapon.has_value(), tracked_triggers, tool_context, s.duplicate);
    if (placement_.PccCycle(s.pad.keys, placing, s.now, tool_context && tracked_triggers, s.duplicate,
                            s.bound ? std::optional(s.sticks.right) : std::nullopt,
                            (BoundFaces(s.controllers) & core::kPadX) != 0)) ask_("gun project next");
    if (!TriggerLadder()) StretchLadder(s, tool);
    PressStrikes(s);
    PressMoves(s);
    RequestReload(s);
    HoldCharge(s, right);
    PressCompassMark(s);
    MarkGestures(s.punch, s.recall, s.cargo_attack, s.cargo_requested, s.reload, s.reload_requested, core::BareHands(s.arms) || (s.punch && fist_strike_.InRow(s.located)));
    if (s.defer) SendPad(s);
}

// What the next frame has to know of this reply.
void BodyFeed::Remember(Step& s) {
    // The game already took the first sample in this clock tick. Its action still covers the second.
    if (!s.duplicate) {
        vehicle_ = s.vehicle;
        if (s.reported_vehicle) vehicle_at_ = *s.reported_vehicle ? s.now : 0;
        wheel_confirmed_ = s.wheeled;
        truck_ = s.truck;
        motorcycle_ = s.motorcycle;
        backpack_ = core::BackpackOn(s.arms) && !on_ladder_ && !on_rope_ && !on_zipline_ && InWorld() && !held_;
        ledge_ = core::LedgeBefore(s.arms);
        moves_.clung = core::Clung(s.arms);
        grenades_spent_ = core::GrenadesSpent(s.arms);
        if (const auto shape = core::GunShapeOf(s.arms)) gun_shape_ = *shape;
        hand_uses_ = core::HandUses(s.arms);
        at_straps_ = core::AtStraps(s.arms);
        fists_ = core::FistHands(s.arms) || (fists_ && core::Hurt(s.arms));  // whoever is hit may still throw a fist
        const auto held_piece = core::StrikeCargo(s.arms, shielding_);
        if (held_piece != strike_piece_) cargo_strike_.Cancel();
        if (!held_piece) for (auto& pressure : pressures_) pressure.Begun(s.now);
        strike_piece_ = held_piece;
        if (s.weapon) drum_ = *s.weapon && (core::LoadsADrum(s.arms) || (drum_ && !core::ReadyFirearm(s.arms)));
        // The reply that calls the hand busy offers no magazine either. The one in the hand keeps the last offer.
        ShowMagazines(s, std::exchange(magazine_, s.hand_spared ? magazine_ : core::AimedFirearm(s.arms, true)));
        near_cargo_ = core::CargoNear(s.arms);
        cargo_prompt_ = core::CargoOffered(s.arms);
        if (s.weapon) hand_fed_ = *s.weapon && core::HandFed(s.arms).value_or(hand_fed_);
        if (magazine_) long_fed_ = magazine_->long_gun;
    } else if (s.physical[0] && s.in_hand.pickup && (s.in_hand.pickup == reload_.motion().pickup || seating_)) magazines_ = s.in_hand;
    ShowSpare(s.frame, s.controllers, s.located, s.weapon.value_or(armed_) && vehicle_ == false && !on_zipline_ && InWorld() && !held_ &&
                                                     !s.centred && !s.controllers.input.left.menu && (!Own() || own_->spare));
    ConfirmReload(s);
    // A reply that says nothing, as a stale one, keeps the gun's controls a moment: falling back to the straps would fire.
    constexpr std::uint64_t kArmedMs = 200;
    if (s.weapon) {
        armed_ = *s.weapon;
        spray_ = armed_ ? core::SprayOut(s.arms) : std::nullopt;
        aiming_ = armed_ && core::Aiming(s.arms).value_or(false);
        armed_at_ = s.now;
    } else if (s.now - armed_at_ > kArmedMs) {
        armed_ = aiming_ = false;
        spray_.reset();
    }
}

void BodyFeed::End() {
    spray_.reset(), spray_at_.reset(), spray_hand_ = {}, spray_grip_ = false;
    spray_status_ = {};
    magazines_ = spare_ = {};
    ResetCalibration();
    reload_reply_ = {};
    reload_confirmed_ = {};
    seating_.reset();
    checking_.clear();
    on_zipline_ = zipline_down_ = false;
    zipline_grips_ = 0;
    unstable_ = false;
    requests_ = 0;
    gun_ = {};
    charge_ = {};
    grenade_.reset();
    grenade_grip_.Reset();
    grenade_away_ = grenade_back_ = false;
    hand_emptied_.reset();
    placement_ = {};
    ForgetPlant(); ladder_length_.Cancel(); two_hands_.Cancel(); left_on_ladder_.reset(); both_raise_ = false;
    sight_ = false;
    menu_ = core::MenuStick::Analog;
    vehicle_.reset();
    visor_press_ = {};
    compass_ = {};
    visor_armed_ = visor_holds_x_ = ride_camera_ = carrier_ = can_mark_ = false;
    vehicle_at_ = 0;
    wheel_confirmed_ = false;
    vehicle_pedal_blocked_ = {};
    fists_ = false;
    ClearWalkingHands();
    punch_ = {}; fist_strike_ = {};
    cargo_strike_ = {}; hip_ = {}; magazine_.reset();
    reload_ = {};
    own_.reset();
    bolt_.Reset();
    refilled_ = true;
    unloaded_ = taking_ = false;
    handled_.reset();
    wheel_ = {};
    lever_.LetGo("session_end");
    bars_.LetGo("session_end");
    ledge_pull_.Interrupt();
    ledge_.reset();
    put_away_ = {}; grenades_spent_ = false;
    throttle_ = {};
    truck_ = motorcycle_ = board_ = false;
    board_jump_ = {}; board_boost_ = {}; turbo_word_.reset();
    board_reach_ = {}; board_piece_.reset();
    board_lean_ = {};
    ears_ = {}; chord_ = {}; map_hands_ = {};
    moves_ = {}; deeds_ = {}; b_at_.reset(); carried_ = {}; SetUseOffer(core::UseOffer::None); collects_ = ride_piece_ = false; prompts_.reset();
    screen_touch_ = {}; flat_screen_ = false;
    arm_run_ = {}; run_carry_ = {}; run_press_ = {}; run_word_.reset(); run_pushed_ = false; on_foot_at_ = 0;
    motion_ = {};
    pressures_ = {};
    until_ = 0;
    crouched_.reset();
    for (Lease* lease : {&arms_, &head_, &pad_}) {
        if (!lease->id.empty()) ask_(std::string(lease->command) + " end " + lease->id);
        lease->id.clear();
    }
}

}  // namespace xr
