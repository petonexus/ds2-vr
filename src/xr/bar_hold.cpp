#include "xr/bar_hold.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "xr/hand_steer.h"

namespace xr {
namespace {

// A hand that pulls the trigger squeezes the grip less. Once closed, only a hand that really opens lets go.
constexpr float kOpen = .35f, kClosed = .65f, kLetGo = .20f;
constexpr float kReach = .20f;                    // metres from a handle to the grip that closes on it
constexpr std::uint64_t kHandleWait = 150;        // ms for a reply that says where the handle is, and for one that says it is none
constexpr std::uint64_t kUnseen = 1000, kKeeps = 250;  // ms that a lost hand stays on the bar, and keeps its steering
constexpr std::uint64_t kGap = 100;               // ms between two samples of one closing hand
// Of the stick as the pad has it, whose full reach is 0.85 of its way. A worn one with a thumb at rest on it says up to 0.29.
constexpr float kThumbPush = .42f, kThumbRest = .32f;
constexpr float kLockMs = 400;                    // from the lock to straight, and back to the hands
constexpr float kRest = .055f, kLock = .52f;      // radians: the game turns its bar 30 degrees at the lock, so the hands and it agree
constexpr float kSettle = .0175f;                 // radians in a second that a straight bar follows a rider who slowly turns on the seat
constexpr float kSettleWay = .01f;                // metres in a second, for a single hand that slowly moves aside
constexpr float kTremble = .02f;                  // metres that one hand goes ahead of the other without a turn, on a narrow bar
constexpr float kApart = .09f;                    // metres between the hands, level, that make a direction

bool Squeezes(const HandInput& input) { return !input.squeeze_inactive && input.squeeze >= 0 && input.squeeze <= 1; }

// Beside the ear, where a hand turns the head's own controls (core/ear_pad.h), and a little around it.
bool AtEar(const std::optional<core::Pose>& head, const std::optional<core::Pose>& grip, std::size_t side) {
    if (!head || !grip) return false;
    const auto at = core::Rotate(core::Conjugate(head->orientation), grip->position - head->position);
    const core::Vec3 ear{side ? .14f : -.14f, -.04f, .07f};
    return core::Length(at - ear) < .18f;
}

std::int16_t Axis(float value) { return static_cast<std::int16_t>(std::lround(std::clamp(value, -1.f, 1.f) * 32767.f)); }

}  // namespace

core::BarState BarHold::state() const {
    return {let_go_, static_cast<int>(std::lround(steering_ * 100)), (hands_[0].held ? 1u : 0u) | (hands_[1].held ? 2u : 0u)};
}

void BarHold::Release(Grip& hand, const char* why) {
    if (hand.held) let_go_ = why;
    hand = {};
}

void BarHold::LetGo(const char* why) {
    for (auto& hand : hands_) Release(hand, why);
    const auto* reason = let_go_;
    *this = {};
    let_go_ = reason;
}

void BarHold::Miss(std::uint64_t now) {
    for (auto& hand : hands_)
        if (hand.held && (now < hand.seen || now - hand.seen > kUnseen)) Release(hand, "hand_lost");
}

void BarHold::Draw(core::GripSample& hands, const ControllerFrame& frame) {
    hands.bars = 0;
    if (!frame.focused) return;
    for (std::size_t side = 0; side < hands_.size(); ++side) {
        auto& hand = hands_[side];
        const auto& input = frame.input[side ? Hand::Right : Hand::Left];
        if (!hand.held || (input.active && !(Squeezes(input) && input.squeeze > kLetGo))) continue;
        if (hands.grips[side]) {
            hand.drawn = hands.grips[side];
            hand.curl = hands.curls[side];
        } else if (hand.drawn) {
            hands.grips[side] = hand.drawn;
            hands.curls[side] = hand.curl;
            hands.paused |= 1u << side;
        }
        if (hands.grips[side]) hands.bars |= 1u << side;
    }
}

void BarHold::Follow(std::size_t side, std::uint64_t time, const Sample& now) {
    auto& hand = hands_[side];
    const auto& input = now.frame.input[side ? Hand::Right : Hand::Left];
    const auto& grip = now.hands.grips[side];
    const bool seen = input.active && grip && !(now.hands.paused >> side & 1);
    const bool full = now.bar && !(*now.bar)[side];
    if (hand.held) {
        // A controller that went away reports an open hand. Only one that is there can say so.
        if (input.active && !(Squeezes(input) && input.squeeze > kLetGo)) {
            const bool open = Squeezes(input);
            Release(hand, open ? "open_hand" : "no_grip_button");
            hand.open = open && !now.duplicate && seen;
            hand.at = time;
            return;
        }
        if (AtEar(now.head, now.physical[side], side)) return Release(hand, "at_ear");
        if (!now.bar || !full) hand.full.reset();
        else if (!hand.full) hand.full = time;
        else if (time - *hand.full > kHandleWait) return Release(hand, "hand_full");
        if (seen) hand.seen = time;
        return;
    }
    if (!now.takes || !seen || !Squeezes(input)) {
        hand.open = false;
        hand.closed = 0;
        return;
    }
    if (time < hand.at || time - hand.at > kGap) {
        hand.open = false;
        hand.closed = 0;
    }
    if (now.duplicate) return;
    hand.at = time;
    if (input.squeeze <= kOpen) {
        hand.open = true;
        hand.closed = 0;
        return;
    }
    if (!hand.open || input.squeeze < kClosed) return;
    // The place of the handle can be missing for a frame. Wait a moment for it, so the close is not spent.
    if (!hand.closed) hand.closed = time;
    if (!now.bar && time - hand.closed <= kHandleWait) return;
    hand.open = false;  // a hand that closed elsewhere does not catch the bar as it passes
    hand.closed = 0;
    if (!now.bar || full || core::Length(grip->position - *(*now.bar)[side]) > kReach) return;
    hand.held = hand.click = true;
    hand.seen = time;
    hand.full.reset();
    both_ = Both();
}

// How far the hands turn the bar. False while no hand that steers is in sight.
bool BarHold::Aim(std::uint64_t time, float passed, const Sample& now) {
    unsigned there = 0;
    for (std::size_t side = 0; side < hands_.size(); ++side)
        if (hands_[side].held && hands_[side].seen == time && now.physical[side]) there |= 1u << side;
    const auto span = there == 3 ? now.physical[1]->position - now.physical[0]->position : core::Vec3{};
    const float apart = std::hypot(span.x, span.z);
    if (!there || (there == 3 && apart <= kApart)) return false;
    // A hand that the cameras miss for a moment still has its part of the bar.
    const bool holds = (!(steers_ & 1) || hands_[0].held) && (!(steers_ & 2) || hands_[1].held);
    if (there != steers_ && (there & steers_) == there && holds && time - seen_ <= kKeeps) return false;
    // Another hand came, or one of the two left. The bar is where it is, and the hands that hold it now go on from there.
    const bool other = std::exchange(steers_, there) != there;
    seen_ = time;
    if (there == 3) {
        // The right hand towards the player and the left one away from him turn the bar to the right.
        const float angle = std::atan2(span.z, span.x), rest = std::max(kRest, std::atan(kTremble / apart));
        if (other) straight_ = aim_ ? angle - std::copysign(rest + std::abs(aim_) * (kLock - rest), aim_) : angle;
        const float turn = std::remainder(angle - straight_, 2 * std::numbers::pi_v<float>);
        aim_ = std::clamp(std::copysign(std::max(0.f, std::abs(turn) - rest) / (kLock - rest), turn), -1.f, 1.f);
        if (!aim_) straight_ += std::clamp(turn, -kSettle * passed / 1000, kSettle * passed / 1000);
    } else {
        const float at = now.physical[there >> 1]->position.x;
        aside_ = other ? at : FollowHand(aside_, at, passed);
        if (other) straight_ = at - HandWay(aim_, kBarWay);
        aim_ = HandSteer(aside_ - straight_, kBarWay);
        if (!aim_) straight_ += std::clamp(aside_ - straight_, -kSettleWay * passed / 1000, kSettleWay * passed / 1000);
    }
    return true;
}

void BarHold::Steer(core::PadSample& pad, const Sample& now) {
    if (!Both()) both_ = false;
    if (!Any()) {
        steers_ = 0;
        if (!steering_) {
            aim_ = 0;
            thumb_ = catching_ = false;
            return;
        }
    }
    // Below a real push the stick says nothing while a hand holds the bar.
    const auto steer = [&] { if (Any() || steering_) pad.sticks.left = {Axis(steering_), 0}; };
    if (now.duplicate) {
        if (!thumb_) steer();
        return;
    }
    const float passed = static_cast<float>(std::min<std::uint64_t>(pad.time - std::min(steered_, pad.time), 50));
    steered_ = pad.time;
    const bool seen = Aim(pad.time, passed, now);
    if (!seen && (!Any() || pad.time - seen_ > kKeeps)) {
        aim_ = 0;
        catching_ = true;
    }
    const float x = pad.sticks.left.x / 32767.f, y = pad.sticks.left.y / 32767.f;
    if (thumb_ || std::hypot(x, y) > kThumbPush) {
        thumb_ = std::hypot(x, y) > kThumbRest;
        steering_ = Any() ? std::clamp(x, -1.f, 1.f) : 0;
        catching_ = true;
        if (thumb_) return;
    }
    // After the thumb, a lost hand or an open one the steering goes to its place instead of jumping there.
    const float wanted = StickFor(aim_), step = catching_ ? passed / kLockMs : 2.f;
    if (std::abs(wanted - steering_) <= step) {
        steering_ = wanted;
        if (seen) catching_ = false;
    } else steering_ += std::copysign(step, wanted - steering_);
    steer();
}

void BarHold::Drive(core::PadSample& pad, const Sample& now) {
    for (std::size_t side = 0; side < hands_.size(); ++side) Follow(side, pad.time, now);
    Miss(pad.time);
    Steer(pad, now);
}

}  // namespace xr
