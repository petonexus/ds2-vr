// Ladders, ropes and the zipline.
#include <algorithm>
#include <cmath>

#include "core/body_request.h"
#include "core/gun_events.h"
#include "xr/body_step.h"

namespace xr {

void BodyFeed::RideZipline(Step& s) {
    // A confirms the native goal on the zipline. Off the line it is a Y tap.
    // Neither an old press nor a delayed Y release may cross that boundary.
    const bool was_zipline = on_zipline_;
    const auto line = s.duplicate ? std::optional(on_zipline_) : core::ZiplineActive(s.arms);
    if (InWorld() && (line.value_or(on_zipline_) != on_zipline_ || (!line && on_zipline_))) {
        on_zipline_ = line.value_or(on_zipline_);
        buttons_.Enter(!on_zipline_ && focused_ && !held_, s.physical_keys);
        s.pad.keys.buttons &= static_cast<std::uint16_t>(~kChoiceKeys);
        s.punch = s.reload = s.recall = false;
    }
    if ((was_zipline || on_zipline_) && (!s.bound || s.thumb.stick_y < -.3f)) {
        zipline_down_ = true;
    } else if (s.bound && std::hypot(s.thumb.stick_x, s.thumb.stick_y) <= .3f) zipline_down_ = false;
    if (on_zipline_ || was_zipline || zipline_grips_) {
        for (std::size_t i = 0; i < pressures_.size(); ++i) {
            const auto& input = i ? s.controllers.input.right : s.controllers.input.left;
            const bool open = focused_ && s.physical[i] && input.active && !input.squeeze_inactive &&
                              input.squeeze >= 0 && input.squeeze <= .4f;
            if (open) zipline_grips_ &= ~(1u << i);
            else if (on_zipline_ || was_zipline) zipline_grips_ |= 1u << i;
        }
    }
}

void BodyFeed::Climb(Step& s) {
    // A newer XR pose may release the grip inside one game tick. Only a fresh ladder reply can move the stick.
    if (!s.duplicate) {
        const auto ladder = core::LadderActive(s.arms), rope = core::RopeActive(s.arms), vertical = core::RopeVertical(s.arms);
        if (ladder != on_ladder_ || rope != on_rope_ || vertical != vertical_rope_) climb_.Interrupt();
        on_ladder_ = ladder;
        on_rope_ = rope;
        vertical_rope_ = vertical;
        const auto spot = core::LadderAt(s.arms);
        near_top_ = spot && spot->NearTheTop();
    }
    if ((on_ladder_ || on_rope_ || (s.vehicle == true && !ride_fires_)) && InWorld())
        s.pad.keys.buttons &= static_cast<std::uint16_t>(~core::kPadRightShoulder);
    if (hands_climb_ && HandsCanClimb(s)) {
        // Down a rope the stick stays: there has to be a way out that needs no gesture. So it does up the last of a ladder, where no bar
        // is left above the hands. In the headset session S016 he pushed it there for two seconds, and nothing moved.
        const auto stick = s.sticks.left;
        const bool out = !Rests(stick) && std::abs(int{stick.y}) >= std::abs(int{stick.x}) && (on_rope_ ? stick.y < 0 : near_top_ && stick.y > 0);
        s.sticks.left = out ? core::PadStick{0, stick.y} : core::PadStick{};
        s.pad.sticks.left = out ? core::PadStick{0, s.pad.sticks.left.y} : core::PadStick{};
    }
    const bool calm = focused_ && !held_ && !armed_ && !s.centred && InWorld() && !pad_.id.empty() &&
                      s.before == stance_.degrees() && s.eyes_before_turn.rotation && s.eyes_before_turn.position &&
                      Rests(s.sticks.left) && Idle(s.sticks.right) && !s.other_buttons;
    PullRope(s, calm);
    const bool holds = HoldLadder(s, calm);
    if (JumpOffTheTop(s, calm) || holds) return climb_.Interrupt();
    if (on_ladder_ && s.defer && calm && Idle(s.sticks.left) && s.same_tracking && !s.pad.keys.buttons &&
        !s.physical_keys.left_trigger && !s.physical_keys.right_trigger && s.pedal_tracked[0] && s.pedal_tracked[1] &&
        !s.controllers.input.left.squeeze_inactive && !s.controllers.input.right.squeeze_inactive) {
        const core::Pose tracked{*s.eyes_before_turn.rotation, *s.eyes_before_turn.position};
        const auto step = climb_.Step(s.located, tracked, {s.now, s.physical, s.grips.curls}, !s.duplicate);
        if (step == core::LadderPull::Direction::Up) Did(core::Taken::Climb, "LadderTop");
        if (!s.duplicate && step != core::LadderPull::Direction::Rest)
            s.pad.sticks.left = {0, static_cast<std::int16_t>(step == core::LadderPull::Direction::Up ? 32767 : -32768)};
    } else climb_.Interrupt();
}

// Whether two hands can do all that the stick does here. It comes back at once when they cannot, so that nobody hangs there for good:
// one is out of sight, something is out, or the game does not say where the bars are, or where he is on the rope. Where the rope only
// follows a walk he walks.
bool BodyFeed::HandsCanClimb(const Step& s) const {
    if (!s.defer || !focused_ || held_ || armed_ || !InWorld() || pad_.id.empty()) return false;
    if (!s.pedal_tracked[0] || !s.pedal_tracked[1] || s.controllers.input.left.squeeze_inactive || s.controllers.input.right.squeeze_inactive) return false;
    if (on_ladder_) return s.duplicate || core::LadderAt(s.arms);
    return vertical_rope_ && (s.duplicate || core::RopePlace(s.arms));
}

// Up and down by the hands on the rungs and the rails. True while one holds; until then, and with the bars out of reach, a stroke
// of the arm climbs a step (core::LadderPull).
bool BodyFeed::HoldLadder(Step& s, bool calm) {
    if (!calm || !on_ladder_) {
        ladder_.Interrupt();
        return false;
    }
    const auto spot = core::LadderAt(s.arms);  // none in the refusal of a repeated sample
    const int way = ladder_.Step(s.located, s.grips, *s.head.position, spot, !s.duplicate);
    if (way > 0) Did(core::Taken::Climb, "LadderTop");
    if (!ladder_.Holding()) return false;
    if (!s.defer) return true;
    if (!s.duplicate) s.pad.sticks.left = {0, static_cast<std::int16_t>(way * 32767)};
    // A fist round a bar squeezes the whole controller. That presses nothing in the game.
    for (std::size_t side = 0; side < 2; ++side) {
        if (!ladder_.hold(side)) continue;
        (side ? s.pad.keys.right_trigger : s.pad.keys.left_trigger) = 0;
        s.pad.keys.buttons &= static_cast<std::uint16_t>(~(side ? core::kPadRightShoulder : core::kPadLeftShoulder));
    }
    return true;
}

// At the last bar, with rock before him: both hands pulled down take the game's jump, straight at the ladder. True while this has the stick.
bool BodyFeed::JumpOffTheTop(Step& s, bool calm) {
    if (!calm || !top_by_pull || *top_by_pull == 0) {
        ladder_top_.Interrupt();
        return false;
    }
    const core::Pose head{*s.head.rotation, *s.head.position};
    if (!on_ladder_) ladder_top_.Leave();
    else if (ladder_top_.Step(s.located, s.grips, head, core::LadderAt(s.arms), core::LadderRefused(s.arms))) {
        walking_ticks_ = {core::Tick{.5f, 40}, core::Tick{.5f, 40}};
    }
    if (!s.defer) return false;
    if (ladder_top_.Asks(s.located)) {
        s.pad.sticks.left = {0, 32767};
        return true;
    }
    if (!ladder_top_.Going(s.located)) return false;
    if (const auto way = ladder_top_.Way(head)) {
        const auto push = [](float part) { return static_cast<std::int16_t>(std::lround(std::clamp(part, -1.f, 1.f) * 32767)); };
        s.pad.sticks.left = {push(way->across), push(way->ahead)};
    }
    if (ladder_top_.Presses(s.located)) s.pad.keys.buttons |= core::kPadA;
    return true;
}

// The game offers to climb onto something, and a hand on its edge pulls. That hand is read for nothing else until it opens.
// Whatever is out goes away first, and the pull waits for that. A hand grenade that was the last one goes away by itself.
void BodyFeed::PullLedge(Step& s) {
    const bool here = InWorld() && focused_ && !held_ && !s.centred && vehicle_ == false && !on_ladder_ && !on_rope_ && !on_zipline_ &&
                      !s.controllers.input.left.menu && !arms_.id.empty() && !pad_.id.empty() &&
                      !grenade_away_;  // to climb it is put away, and it is in the air
    // Whoever aims or throws goes on with that, and takes no edge. The game takes its offer back meanwhile.
    const bool aims = Aims(s.previous_requests);
    edge_lit_ = false;
    if (here && (!aims || ledge_pull_.Busy())) HoldEdge(s, aims);
    else {
        ledge_pull_.Interrupt();
        edge_fades_ = {};
    }
    constexpr int kReleased = 16;  // as in AimRight
    finger_waits_ = finger_wait_.Step(s.located, s.physical_keys.right_trigger > kReleased, EdgeOrAim(), s.controllers.input.right.squeeze);
    QuietEdge(s);
    if (put_away_.Step(s.located, here && ((ledge_pull_.PutsAway() && armed_) || grenades_spent_))) s.pad.keys.buttons |= core::kPadRight;
}

void BodyFeed::HoldEdge(Step& s, bool aims) {
    const auto out = !armed_ ? core::HandsHold::Nothing : grenade_ ? core::HandsHold::Grenade : core::HandsHold::Gun;
    auto hands = s.grips;
    for (std::size_t side = 0; side < 2; ++side) {
        const auto& input = side ? s.controllers.input.right : s.controllers.input.left;
        // A hand that is busy elsewhere takes no edge. One that has it keeps it, also where its pull ends beside a box.
        const bool busy = hand_uses_[side] == core::HandUse::Cargo || near_cargo_[side] || breath_.holds(side) || (!side && s.in_hand.pickup);
        if (!input.active || input.squeeze_inactive || (busy && !ledge_pull_.Has(side))) hands.grips[side].reset();
    }
    // The left hand is empty beside a gun, unless it goes for the gun itself or for its next magazine.
    const auto &left = s.grips.grips[0], &right = s.grips.grips[1];
    const bool supports = out == core::HandsHold::Gun && left &&
                          (core::AtTheBelt(left->position) || (right && core::TakesTheGun(*right, left->position, gun_shape_)));
    const core::LedgeUse use{climbs_with_both_, out, supports, aims};
    const bool asks = ledge_pull_.Step(s.located, hands, ledge_, use);
    // An edge that a hand could take lights up under it, also while the other one holds. One that is taken has the glove on it.
    const bool shows = ledge_ && !ledge_->climbing && (ledge_->offered || out == core::HandsHold::Nothing);
    for (std::size_t side = 0; side < 2; ++side) {
        std::optional<core::EdgeGlow> could;
        if (shows && hands.grips[side] && !ledge_pull_.Has(side)) {
            const auto at = hands.grips[side]->position;
            could = core::EdgeGlow{ledge_->Nearest(at), ledge_->along, ledge_->Light(at, use.Of(side))};
            edge_lit_ |= ledge_->offered && could->light > 0 && !ledge_pull_.holding();
        }
        edge_fades_[side].Step(s.located, could);
    }
    if (asks) s.pad.keys.buttons |= core::kPadX;
    for (std::size_t side = 0; side < 2; ++side) {
        if (ledge_pull_.TakeClick(side)) walking_ticks_[side] = {.35f, 25};
    }
}

// The finger of a hand on an edge pulls nothing, nor does that of one that may still be closing there.
void BodyFeed::QuietEdge(Step& s) {
    if (ledge_pull_.holding() & 1) s.pad.keys.left_trigger = 0;
    if ((ledge_pull_.holding() & 2) || finger_waits_) s.pad.keys.right_trigger = 0;
}

// The hands alone, one after the other: each that closes above and comes down a little is a whole step up, and each that closes below
// and goes up is one down. The stick climbs too, and while it is pushed the hands do not, so the two never add up.
void BodyFeed::PullRope(Step& s, bool calm) {
    const bool elsewhere = !s.duplicate && !on_rope_ && core::InVehicle(s.arms);  // and not just a reply that says nothing
    if (!calm || elsewhere) return rope_climb_.Interrupt();
    const auto spot = core::RopePlace(s.arms);  // none in the refusal of a repeated sample
    const core::Pose head{*s.eyes_before_turn.rotation, *s.eyes_before_turn.position};
    const int way = rope_climb_.Step(s.located, head, {s.now, s.physical, s.grips.curls}, spot, !s.duplicate);
    if (way) Did(core::Taken::Rope, way > 0 ? "RopeUp" : "RopeDown");
    if (!s.defer || !spot || !(way || rope_climb_.Holding())) return;  // a step that has begun is made also when the hand opens
    const auto push = [](float part) { return static_cast<std::int16_t>(std::lround(std::clamp(part, -1.f, 1.f) * 32767)); };
    const auto along = static_cast<float>(way);
    s.pad.sticks.left = way ? core::PadStick{push(spot->across * along), push(spot->ahead * along)} : core::PadStick{};  // he hangs from it
}

}  // namespace xr
