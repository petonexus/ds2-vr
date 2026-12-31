#include "core/reload_motion.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/head_sample.h"
#include "core/support_grip.h"

namespace core {
namespace {

constexpr Vec3 kHip{-.24f, -.68f, .10f};  // right, up and ahead of the eyes
// The game's aim state returns before it reads any input while one animation tag is set, INFERRED to be the raise of the gun, and
// a press counts only on its first frame. The eight quick shots of one session left 172 to 281 ms after the aim was confirmed.
constexpr std::uint64_t kRaisedMs = 300, kAimWaitMs = 500;
// How long a carried magazine waits for a hand to be seen again, and then for the game to offer the magazine again.
constexpr std::uint64_t kLostMs = 500, kOfferMs = 200;
// Between two samples. A frame of 101 ms took the magazine out of a closed hand in one session, so that hand has more time.
constexpr std::uint64_t kGapMs = 80, kCarryGapMs = 250;
constexpr float kOpened = .35f, kShooting = .35f;

// Generous on purpose: a player reaches down without looking, sitting or standing, with the head turned either way.
bool AtHip(const Pose& eyes, Vec3 hand) {
    const auto forward = HeadForward(eyes.orientation);
    const auto from = hand - eyes.position;
    const float side = Dot(from, Cross(forward, {0, 1, 0})), ahead = Dot(from, forward);
    return side >= -.62f && side <= .06f && ahead >= -.45f && ahead <= .42f && from.y >= -1.10f && from.y <= -.40f;
}

}  // namespace

Pose Hips::Magazine(const Pose& eyes, std::uint64_t now) {
    const auto ahead = HeadForward(eyes.orientation);
    const float head = std::atan2(-ahead.x, -ahead.z);
    const auto elapsed = now > last_ ? now - last_ : 0;
    if (!yaw_ || elapsed > 1000) yaw_ = head;
    last_ = now;
    constexpr float kTurn = .9f;  // a neck turns this far before the body has to follow
    const float off = std::remainder(head - *yaw_, 6.2831853f);
    const bool level = Rotate(eyes.orientation, {0, 0, -1}).y > -.35f;
    *yaw_ += level ? off * std::min(1.f, elapsed * .003f) : off - std::clamp(off, -kTurn, kTurn);
    const float half = *yaw_ * .5f;
    const Vec3 forward{-std::sin(*yaw_), 0, -std::cos(*yaw_)};
    return {{0, std::sin(half), 0, std::cos(half)},
            eyes.position + Cross(forward, {0, 1, 0}) * kHip.x + Vec3{0, kHip.y, 0} + forward * kHip.z};
}

bool ReloadMotion::Wait(std::uint64_t now, const GripSample& hands, bool grip_active) {
    const bool seated = Seated(now);
    if (!Carrying(now) || (hands.grips[1] && (seated || hands.grips[0]))) return false;
    if (seated && !pending_) {
        if (sent_) {  // done, and pressing on after the loss would be a second request
            *this = {};
            return false;
        }
        pending_ = std::exchange(until_, 0);
    }
    if (!pause_) pause_ = now;
    const char* why = !seated && !grip_active ? "grip_lost" : !seated && !(hands.curls[0].grip > kOpened) ? "opened_while_lost"
                    : !(hands.curls[1].index <= kShooting) ? "right_trigger"
                    : now < *pause_ || now - *pause_ > kLostMs ? "tracking_lost" : nullptr;
    if (why) {
        *this = {};
        refusal_ = why;
        return false;
    }
    if (carry_) {
        carry_->ready = 0;  // under the gun before the loss says nothing about now
        tick_ = {};
        props_.ready = false;
        props_.contact.reset();
        props_.approach.reset();
        props_.last.reset();
    }
    aimed_since_.reset();
    return true;
}

bool ReloadMotion::Outlasts(std::uint64_t now, bool busy) {
    if (!busy) busy_.reset();
    else if (!busy_) busy_ = now;
    return busy && Carrying(now) && now >= *busy_ && now - *busy_ <= kOfferMs;
}

bool ReloadMotion::Press(std::uint64_t now, ReloadTarget target, const Pose& eyes, const GripSample& hands, bool grip_active,
                         bool supporting, bool allow_rack, bool aimed, bool offered, bool physical) {
    const auto cancel = [&](const char* why = nullptr) {
        if (why && (carry_ || pending_)) refusal_ = why;
        carry_.reset();
        pause_.reset();
        props_ = {};
        open_ = pumped_ = hip_near_ = false;
        tick_ = {};
        until_ = reaching_ = pending_ = grace_ = 0;
        offered_ = true;
        return false;
    };
    const bool seated = Seated(now);
    if (last_ && (now < *last_ || (now == *last_ && !seated))) return cancel("repeated_time");
    const auto before = std::exchange(last_, now);
    const bool long_gun = target.long_gun, drum = target.drum;
    const bool resumed = std::exchange(pause_, {}).has_value();  // the first sample after a loss, with both hands somewhere new
    const auto longest = seated ? kLostMs : carry_ && !carry_->rack ? kCarryGapMs : kGapMs;
    if (std::exchange(weapon_, target) != target || (before && now - *before > longest && !resumed))
        cancel("gun_or_time_gap");
    if (resumed && carry_ && hands.curls[0].grip <= kOpened) return cancel("opened_while_lost");
    if (!aimed) aimed_since_.reset();
    else if (!aimed_since_) aimed_since_ = now;
    if (resumed && carry_) grace_ = now + kOfferMs, offered_ = false;
    else if (offered) offered_ = true;
    else if (!offered_ && !hands.grips[0]) grace_ = now + kOfferMs;  // no offer can come without the left hand
    const bool raised = aimed && now - *aimed_since_ >= kRaisedMs;
    const auto& left = hands.curls[0];
    const auto& right = hands.curls[1];
    if (Seated(now)) {
        if (!(right.index >= 0 && right.index <= kShooting)) return cancel("right_trigger");
        // Once a real opening completed the gesture, losing the grip cannot shorten that one press.
        if (now < until_) return true;
        // Send the request with the game's aim, or without it if that never comes. Lost and found, the gun rises anew.
        if (resumed) pending_ = now + kAimWaitMs;
        if (!raised && now < pending_) return false;
        pending_ = 0;
        until_ = now + 90;
        sent_ = false;
        return true;
    }
    const bool left_aim = left.index >= .7f;
    // A finger resting on the trigger is no shot. Past a third it is, and no magazine is changed while firing.
    if (!hands.grips[0] || !hands.grips[1]) return carry_ || now < until_ ? cancel("hand_lost") : false;
    if (!(left.index >= 0 && left.index <= 1 && left.grip >= 0 && left.grip <= 1 && right.index >= 0 && right.index <= .35f)) {
        if (left.grip >= .6f) refusal_ = "right_trigger";
        return cancel("right_trigger");
    }
    const auto hand = hands.grips[0]->position;
    const auto gun = hands.grips[1]->position;
    if (!std::isfinite(Length(hand) + Length(gun) + Length(eyes.position))) return cancel();
    if (now < until_) return supporting && !pumped_ ? cancel() : true;
    pumped_ = false;
    if (!carry_) props_ = {};
    // A missing grip can neither release the magazine nor count as an opening for the next lift.
    if (!grip_active) return cancel("grip_lost");
    if (carry_ && carry_->rack && (!allow_rack || !left_aim)) return cancel("rack_aim");

    if (!carry_) {
        const auto gaze = Rotate(eyes.orientation, {0, 0, -1});
        const float horizontal = std::hypot(gaze.x, gaze.z);
        if (!(horizontal <= 1.01f)) return cancel();
        const auto forward = HeadForward(eyes.orientation);
        const float reach = Dot(gun - eyes.position, forward);
        // The gun may hang anywhere, even low beside the body. Only a hand on it is not at the hip.
        const bool on_gun = supporting || Length(hand - gun) < .20f ||
                            (long_gun && SupportDistance(*hands.grips[1], hand, true) <= .20f);
        const bool at_hip = !on_gun && AtHip(eyes, hand);
        if (left.grip <= .35f) {
            open_ = true;
            reaching_ = 0;
            if (!std::exchange(hip_near_, at_hip) && at_hip && (long_gun || drum)) tick_ = {.22f, 25};
            return false;
        }
        if (left.grip < .6f) return false;
        if (reaching_ && now < reaching_ && at_hip) open_ = true;
        else if (now >= reaching_) reaching_ = 0;
        if (!open_) return false;
        open_ = false;
        reaching_ = 0;
        // A player can look down to find the hip. Keep the forward-facing guard on the rack paths.
        if (long_gun && left_aim && allow_rack && horizontal >= .7f && reach >= .24f) {
            const auto& grip = *hands.grips[1];
            const auto barrel = Rotate(grip.orientation, {0, -1, 0});
            const auto at = Rotate(Conjugate(grip.orientation), hand - gun);
            // Begin near the real fore-end, far enough forward to pull without the controllers meeting.
            if (Dot(barrel, forward) > .75f && ForeEndStart(grip, hand)) {
                carry_ = Carry{now, eyes.position, gun, hand, hand, {}, Rack{barrel, true, supporting}};
                return false;
            }
            // The original side stroke and hip lift must still start free of the support grip.
            if (supporting) { refusal_ = "supporting"; return cancel(); }
            if (reach >= .30f && Dot(barrel, forward) > .75f && at.x >= -.23f && at.x <= -.11f && at.y >= -.16f && at.y <= -.05f &&
                at.z >= -.19f && at.z <= -.04f && Length(hand - SupportGrip(grip, true).position) > .22f) {
                carry_ = Carry{now, eyes.position, gun, hand, hand, {}, Rack{barrel}};
                return false;
            }
        }
        if (!at_hip) {
            // Closing early is part of a quick reach. A grip that closed on the gun belongs to the gun.
            if (on_gun) refusal_ = supporting ? "supporting" : "hand_on_gun";
            else {
                reaching_ = now + 900;
                refusal_ = "away_from_hip";
            }
            return false;
        }
        carry_ = Carry{now, eyes.position, gun, hand, hand};
        refusal_ = "none";
        props_.pickup = now;
        return false;
    }

    auto& c = *carry_;
    const auto step = hand - c.last;
    const auto elapsed = now - c.since;
    if (!resumed && (!before || Length(step) > .02f + .006f * (now - *before))) return cancel("hand_jump");
    // A stroke on the gun is short and still. A magazine in the hand stays there for as long as the hand holds it.
    if (c.rack && (elapsed > 1600 || Length(eyes.position - c.eyes) > .17f || Length(gun - c.gun) > .20f)) return cancel("rack_moved");
    c.last = hand;
    if (c.rack) {
        auto& rack = *c.rack;
        const auto& grip = *hands.grips[1];
        // Pull relative to the firing hand. Moving the rifle or leaning with both hands is not a stroke.
        const auto moved = (hand - c.start) - (gun - c.gun);
        const float back = -Dot(moved, rack.barrel);
        if (elapsed > 1300 || Length(gun - c.gun) > .055f || Length(hand - gun) < (rack.fore_end ? .14f : .12f) ||
            !(Dot(rack.barrel, Rotate(grip.orientation, {0, -1, 0})) >= .96f) ||
            back < -.04f || back > .24f || Length(moved + rack.barrel * back) > .065f) return cancel();
        if (rack.fore_end) {
            // The arms reply trails the physical squeeze. Require confirmation before the pull gets underway.
            if (supporting) rack.supported = true;
            else if (rack.supported ? left.grip > .4f : (elapsed > 120 || back > .055f)) return cancel();
        } else if (supporting || Length(hand - SupportGrip(grip, true).position) <= .20f) return cancel();
        if (rack.returned) {
            if (Length(moved) > .07f) return cancel();
        } else if (rack.returning.mark > .05f && back > rack.furthest - rack.returning.mark + .045f) return cancel();
        if (back > rack.furthest) rack.furthest = back;
        if (!rack.back) {
            rack.back = rack.pull.Advance(back) && back >= .11f;
            if (rack.back) tick_ = {.32f, 25};
        } else rack.returning.Advance(rack.furthest - back);
        // Cue the hand once it can open. Allow a short drift while relaxing the fingers, never a second pull.
        if (elapsed >= 180 && rack.returning.samples >= 3 && Length(moved) <= .045f) {
            if (!rack.returned) tick_ = {.52f, 35};
            rack.returned = now;
        }
        if (left.grip > .35f) return false;
        if (!rack.returned || now - rack.returned > 180 || (rack.fore_end && !rack.supported))
            return cancel();
        pumped_ = rack.fore_end;
    } else {
        if (supporting) return cancel("supporting");
        const float rise = hand.y - c.start.y;
        const bool lifted = c.lift.Advance(rise);
        const auto travel = Length(hand - c.start);
        if (!c.told && ((lifted && rise >= .07f) || travel >= .15f)) {
            c.told = true;
            if (!drum) props_.drop = now;
            tick_ = {.28f, 22};
        }
        const auto gap = gun - hand;
        // Use the same reference for approach, physical contact and the visible spare. The bolt still uses the real fist.
        const auto fist = MagazineGuide(*hands.grips[1], target.rear);
        const bool firm = physical && !drum;
        const auto distance = [&](const Pose& grip) {
            const float ahead = -Rotate(Conjugate(grip.orientation), hand - grip.position).y;
            const auto offset = long_gun ? Vec3{0, -std::clamp(ahead, .102f, .24f), .084f} : Vec3{0, 0, .062f};
            const auto well = grip.position + Rotate(grip.orientation, offset);
            // The magazine stands out beneath the gun, with the palm lower still.
            constexpr float kStandsOut = .08f;
            const auto below = Rotate(grip.orientation, {0, 0, 1});
            const auto slot = well + below * std::clamp(Dot(hand - well, below), 0.f, kStandsOut);
            return Length(hand - slot);
        };
        // Assisted reloads still accept a release ahead of the grip on a gun with a rear magazine.
        constexpr float kNearWell = .24f;
        const float to_well = distance(fist);
        const bool ready = elapsed >= 120 && travel >= .15f &&
            (to_well <= kNearWell || (!firm && target.rear && distance(*hands.grips[1]) <= kNearWell) ||
             (gap.y >= .09f && gap.y <= .24f && std::hypot(gap.x, gap.z) <= .15f));
        if (ready && !props_.ready && !firm) tick_ = {.52f, 35};
        props_.ready = ready;
        if (!drum && (firm || left.grip > kOpened)) {
            if (!before || now - *before > kGapMs) {
                props_.approach.reset();
                if (firm) props_.contact.reset();
            }
            const bool touched = props_.contact.has_value(), flush = touched && props_.contact->flush;
            props_.Guide(long_gun, *hands.grips[0], fist, firm);
            if (props_.contact && props_.contact->flush && !flush) tick_ = StrongerTick(tick_, {.60f, 28});
            else if (props_.contact && !touched) tick_ = StrongerTick(tick_, {.28f, 20});
        }
        if (ready) c.ready = now;
        // With nothing in the hand to let go of, the fist that arrives is enough. His four came within 9 to 17 cm of the gun.
        constexpr float kAtDrum = .18f;
        const bool arrived = drum && ready && to_well <= kAtDrum;
        if (left.grip > .35f && !arrived) return false;
        // The opening itself can finish a push. In physical mode no old proximity or partial contact can load.
        if (firm) {
            if (!props_.contact || !props_.contact->flush) return cancel("magazine_not_seated");
        } else if (!c.ready || now - c.ready > 250) return cancel("released_away_from_gun");
        props_.seat = now;
        props_.ready = false;
        carry_.reset();
        if (!raised) {
            pending_ = now + kAimWaitMs;
            return false;
        }
        until_ = now + 90;
        sent_ = false;
        return true;
    }
    // Either release requests one native reload. The game owns the magazine, mechanism and ammunition.
    carry_.reset();
    sent_ = false;
    until_ = now + 90;
    return true;
}

}  // namespace core
