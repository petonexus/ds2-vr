#include "xr/pad_sample.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "core/stance.h"
#include "xr/hand_steer.h"

namespace xr {
namespace {

std::int16_t Axis(float value) {
    const float bounded = std::clamp(value, -1.0f, 1.0f);
    return static_cast<std::int16_t>(std::lround(bounded * (bounded < 0 ? 32768.0f : 32767.0f)));
}

core::PadStick Stick(const ControllerFrame& frame, Hand hand) {
    const auto& input = frame.input[hand];
    const auto& grip = frame.pose[frame.StickHand(hand)].grip;
    if (!input.HasInput() || input.stick_inactive || !grip.valid || !grip.tracked ||
        !std::isfinite(input.stick_x) || !std::isfinite(input.stick_y)) return {};
    return {Axis(input.stick_x), Axis(input.stick_y)};
}

// A thumb seldom reaches the rim, and the game walks slower short of it, so in the world this much of the travel is all of
// it. The way of the push stays, and a stick past the rim is left as it is.
constexpr float kFullReach = 0.85f;

core::PadStick Reach(core::PadStick stick) {
    const float x = stick.x / 32767.0f, y = stick.y / 32767.0f, length = std::hypot(x, y);
    if (length <= 0 || length >= 1) return stick;
    const float scale = std::min(1.0f, length / kFullReach) / length;
    return {Axis(x * scale), Axis(y * scale)};
}

}  // namespace

core::PadSticks PadSticksFromFrame(const ControllerFrame& frame) {
    if (!frame.focused) return {};
    return {Stick(frame, Hand::Left), Stick(frame, Hand::Right)};
}

core::PadKeys PadKeysFromFrame(const ControllerFrame& frame) {
    core::PadKeys keys;
    if (!frame.focused) return keys;
    constexpr float kSqueezed = 0.6f;
    const auto held = [&](bool down, core::PadButton button) { if (down) keys.buttons |= button; };
    const auto trigger = [](float value) {
        return std::isfinite(value) ? static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255)) : std::uint8_t{};
    };
    // The panel has resolved Start. It may come from the right stick while the left controller is offline.
    held(frame.input.left.menu, core::kPadStart);
    if (const auto& left = frame.input.left; left.HasInput()) {
        held(left.primary, core::kPadX);
        held(left.secondary, core::kPadY);
        held(left.stick_click, core::kPadLeftStick);
        held(left.squeeze > kSqueezed, core::kPadLeftShoulder);
        keys.left_trigger = trigger(left.trigger);
    }
    if (const auto& right = frame.input.right; right.HasInput()) {
        held(right.primary, core::kPadA);
        held(right.secondary, core::kPadB);
        held(right.stick_click, core::kPadRightStick);
        held(right.squeeze > kSqueezed, core::kPadRightShoulder);
        keys.right_trigger = trigger(right.trigger);
    }
    return keys;
}

std::uint16_t BoundFaces(const ControllerFrame& frame) {
    if (!frame.focused) return 0;
    std::uint16_t bound = 0;
    if (const auto& left = frame.input.left; left.HasInput()) {
        if (!left.primary_inactive) bound |= core::kPadX;
        if (!left.secondary_inactive) bound |= core::kPadY;
    }
    if (const auto& right = frame.input.right; right.HasInput()) {
        if (!right.primary_inactive) bound |= core::kPadA;
        if (!right.secondary_inactive) bound |= core::kPadB;
        if (!right.click_inactive) bound |= core::kPadRightStick;
    }
    return bound;
}

core::PadSample PadFromFrame(std::uint64_t time, const ControllerFrame& frame) {
    return {time, PadSticksFromFrame(frame), PadKeysFromFrame(frame)};
}

void ForTheWorld(core::PadSample& pad, bool armed, bool aiming) {
    constexpr std::uint16_t kBoth = core::kPadLeftShoulder | core::kPadRightShoulder;
    constexpr int kDown = -23000;  // 0.7 of the way, so a turn does not crouch
    auto& keys = pad.keys;
    if (armed) {
        // The left hand on the gun brings up the game's aim; the right trigger fires as it is.
        if (aiming) keys.left_trigger = 255;
    } else if ((keys.buttons & kBoth) == kBoth) {
        keys.left_trigger = keys.right_trigger = 255;
    }
    keys.buttons &= static_cast<std::uint16_t>(~kBoth);
    if (pad.sticks.right.y < kDown && std::abs(pad.sticks.right.x) < -kDown) keys.buttons |= core::kPadRightShoulder;
    pad.sticks.right = {};
    pad.sticks.left = Reach(pad.sticks.left);
}

bool FiresFromRide(const core::PadSticks& sticks) {
    constexpr int kDown = 23000;  // 0.7 of the way, as for the crouch on foot
    return sticks.right.y < -kDown && 2 * std::abs(int{sticks.right.x}) < -int{sticks.right.y};
}

void HandWheel::Drive(core::PadSample& pad, const core::GripSample& hands, std::optional<core::Vec3> eyes, bool thumb_only) {
    constexpr std::uint16_t kBoth = core::kPadLeftShoulder | core::kPadRightShoulder;
    // A little variation around the initial squeeze must not keep moving the wheel's centre.
    const bool closed = (pad.keys.buttons & kBoth) == kBoth ||
                        (level_ && hands.curls[0].grip >= 0.4f && hands.curls[1].grip >= 0.4f);
    pad.keys.buttons &= static_cast<std::uint16_t>(~kBoth);
    pad.sticks.right = {};  // the mod still owns snap turns
    if (thumb_only) {
        level_.reset();
        return;  // keep both axes at the thumb's actual deflection, including small corrections
    }
    auto& stick = pad.sticks.left;
    stick = Reach(stick);

    const auto& [left, right] = hands.grips;
    if (!closed || !eyes || !left || !right) {
        level_.reset();
        return;
    }
    const auto l = left->position - *eyes, r = right->position - *eyes;
    const auto in_front = [](core::Vec3 v) { return v.z < -0.08f && v.z > -0.95f && v.y < 0.20f && v.y > -0.85f; };
    const auto span = r - l;
    if (!in_front(l) || !in_front(r) || !(span.x > 0.14f && span.x < 0.80f && std::abs(span.z) < 0.40f &&
                                         std::abs(l.x + r.x) < 0.84f && core::Length(span) < 0.95f)) {
        level_.reset();
        return;
    }
    // Right hand down turns right. Height differences at pickup are neutral. The real stick always wins.
    const float angle = std::atan2(-span.y, std::hypot(span.x, span.z));
    if (!level_) level_ = angle;
    if (std::hypot(static_cast<float>(stick.x), static_cast<float>(stick.y)) > 6000) return;
    constexpr float kRest = 0.055f, kLock = 0.52f;  // radians, about 3 and 30 degrees
    const float turn = angle - *level_;
    const float amount = std::max(0.0f, std::abs(turn) - kRest) / (kLock - kRest);
    stick = {Axis(std::copysign(amount, turn)), 0};
}

void MotorcycleThrottle::Drive(core::PadSample& pad, const core::GripSample& hands, bool wheel_held, bool duplicate) {
    const auto& [left, right] = hands.grips;
    const float squeeze = hands.curls[1].grip;
    if (!left || !right || hands.paused || !(squeeze >= 0 && squeeze <= 1) ||
        pad.keys.left_trigger || pad.keys.right_trigger) {
        *this = {};
        return;
    }
    if (squeeze <= .35f) {
        *this = {};
        open_ = !duplicate;  // an opening on a repeated sample ends a hold but does not start another
        return;
    }
    if (!wheel_held) {
        *this = {};
        return;
    }
    if (duplicate) return;
    const auto inverse_left = core::Conjugate(left->orientation);
    const auto relative = core::Multiply(inverse_left, right->orientation);
    if (!neutral_) {
        if (!open_ || squeeze < .65f) return;
        neutral_ = BarGrip{right->orientation, relative};
        open_ = rests_ = false;
        return;
    }
    const auto span = right->position - left->position;
    const float length = core::Length(span);
    if (!(length > 0)) return;
    const auto axis = span * (1.f / length);
    const auto twist_about = [](core::Quat now, core::Quat before, core::Vec3 around) {
        const auto delta = core::Multiply(now, core::Conjugate(before));
        const float sine = core::Dot({delta.x, delta.y, delta.z}, around);
        return 2 * std::atan2(delta.w < 0 ? -sine : sine, std::abs(delta.w));
    };
    const auto twist = std::min(twist_about(right->orientation, neutral_->right, axis),
                                twist_about(relative, neutral_->relative, core::Rotate(inverse_left, axis)));
    constexpr float kThrottle = 35.f * std::numbers::pi_v<float> / 180.f;  // the native model's full throttle joint
    if (std::exchange(rests_, false)) slack_ = twist;
    slack_ = std::max(0.f, std::min(slack_, twist));
    pad.keys.right_trigger = static_cast<std::uint8_t>(std::lround(std::clamp((twist - slack_) / kThrottle, 0.f, 1.f) * 255));
}

namespace {

// What the right hand needs to take the lever. The thumb comes first. Where the left hand is, whether it is seen and how hard it
// holds its controller say nothing about the hand on the lever: a driver keeps that one on the wheel, or closed on the lap.
constexpr float kThumbSteers = .30f;  // of the stick's travel; a worn stick with the thumb at rest on it says up to .25
bool MayTake(const core::GripSample& hands, const ControllerFrame& frame) {
    const auto& left = frame.input.left;
    const auto& right = frame.input.right;
    return frame.focused && right.active && !right.squeeze_inactive && hands.grips[1] && !(hands.paused & 2u) &&
           right.squeeze >= 0 && right.squeeze <= 1 && !(std::hypot(left.stick_x, left.stick_y) > kThumbSteers);
}

// The hand closes on the cap or on the shaft below it.
bool OnLever(core::Vec3 hand, core::Vec3 cap) {
    auto away = hand - cap;
    away.y -= std::clamp(away.y, -.20f, 0.f);
    return core::Length(away) <= .20f;
}

// A hand that pulls the trigger squeezes the grip less. Once closed, only a hand that really opens lets go.
constexpr float kLeverOpen = .35f, kLeverLetGo = .20f;
// A thumb resting on the stick must not take the steering from a closed hand, so it needs a real push. In travel after Reach.
constexpr float kThumbPush = .30f / kFullReach, kThumbRest = .20f / kFullReach;
constexpr std::uint64_t kHandleWait = 150;
constexpr std::uint64_t kLeverUnseen = 1000, kLeverKeeps = 250;  // how long a lost hand holds the lever, and its steering
constexpr float kLockMs = 400;  // the steering takes this long from the lock to straight, and back to the hand
// Of 13 grasps recorded from 22 to 24 December most went 4 to 11 cm towards the body in the first second, and then stayed.
constexpr float kSettles = .06f;
constexpr std::uint64_t kSettlesMs = 800;
constexpr float kFollows = .30f;            // no arm goes farther after a lever that the view has moved
constexpr std::uint64_t kFollowsMs = 1000;  // the hand is there this long after the view came to rest

}  // namespace

core::LeverState TruckLever::state() const {
    return {let_go_, centre_ ? static_cast<int>(std::lround(steering_ * 100)) : 0, centre_.has_value()};
}

void TruckLever::LetGo(const char* why) {
    const auto* reason = centre_ ? why : let_go_;
    *this = {};
    let_go_ = reason;
}

void TruckLever::Miss(std::uint64_t now) {
    if (centre_ && (now < seen_at_ || now - seen_at_ > kLeverUnseen)) LetGo("hand_lost");
}

float TruckLever::Following::Left() const {
    const float left = std::clamp(whole, -kFollows, kFollows) - gone;
    return std::abs(left) < 1e-4f ? 0 : left;
}

void TruckLever::Allow(Following& way, float metres, std::uint64_t until) const {
    const float before = way.Left();
    way.whole += metres;
    way.until = until;
    // What the hand already steers that way stays, and the way back to the centre steers too.
    if (const float left = way.Left(); before * left <= 0) way.farthest = left < 0 ? std::min(at_.x, centre_->x) : std::max(at_.x, centre_->x);
}

void TruckLever::Turn(float degrees, std::uint64_t now) {
    if (!centre_ || !degrees) return;
    if (now > follows_.until || !follows_.Left()) follows_ = {}, lever_ = at_;
    // The view turns about the middle of the body, and what stands before it goes to the other side.
    const float turn = std::remainder(degrees, 360.f) * std::numbers::pi_v<float> / 180;
    const float aside = lever_.x, ahead = core::Stance::kEyeSetback - lever_.z;
    lever_.x = aside * std::cos(turn) - ahead * std::sin(turn);
    lever_.z = core::Stance::kEyeSetback - ahead * std::cos(turn) - aside * std::sin(turn);
    Allow(follows_, lever_.x - aside, now + kFollowsMs);
}

void TruckLever::Spend(Following& way, std::uint64_t now) {
    if (now > way.until) way = {};
    const float left = way.Left(), to = std::copysign(1.f, left), further = std::min((at_.x - way.farthest) * to, std::abs(left));
    if (further <= 0) return;
    way.gone += to * further;
    centre_->x += to * further;
    // The other way begins from there too.
    settles_.farthest += to * further;
    follows_.farthest += to * further;
}

void TruckLever::Draw(core::GripSample& hands, const ControllerFrame& frame) {
    const auto& right = frame.input.right;
    if (!centre_ || !frame.focused || (right.active && !(right.squeeze > kLeverLetGo && right.squeeze <= 1))) return;
    if (hands.grips[1]) {
        drawn_ = hands.grips[1];
        curl_ = hands.curls[1];
    } else if (drawn_) {
        hands.grips[1] = drawn_;
        hands.curls[1] = curl_;
        hands.paused |= 2u;
    }
    hands.lever = hands.grips[1].has_value();
}

void TruckLever::Take(const core::PadSample& pad, const core::GripSample& hands, const ControllerFrame& frame, bool duplicate,
                      std::optional<core::Vec3> handle) {
    const auto& right = frame.input.right;
    if (!MayTake(hands, frame)) {
        // The thumb has the controls. A right hand that was open meanwhile is still open when they let go.
        const bool tracked = frame.focused && right.active && !right.squeeze_inactive && hands.grips[1] && !hands.paused &&
                             right.squeeze >= 0 && right.squeeze <= 1;
        // A repeated sample cannot start an opening but never ends one. A hand closed under the thumb keeps its opening only if
        // it closed on the lever, never somewhere else, as on the two-handed wheel.
        open_ = tracked && (right.squeeze <= kLeverOpen ? open_ || !duplicate
                            : open_ && (right.squeeze < .65f || !handle || OnLever(hands.grips[1]->position, *handle)));
        closed_at_ = 0;
        last_ = open_ ? pad.time : 0;  // the opening is still fresh when the controls come back
        return;
    }
    if (pad.time < last_ || pad.time - last_ > 100) {
        open_ = false;
        closed_at_ = 0;
    }
    const bool open = right.squeeze <= kLeverOpen;
    // A repeated sample can neither start an opening nor close the hand, and it does not spend an opening either.
    if (duplicate) {
        if (open) closed_at_ = 0;
        return;
    }
    last_ = pad.time;
    if (open) {
        closed_at_ = 0;
        open_ = true;
        return;
    }
    if (!open_ || right.squeeze < .65f) return;
    // The truck's handle sample can be missing for a frame. Wait a moment for it, so the close is not spent.
    if (!closed_at_) closed_at_ = pad.time;
    if (!handle && pad.time - closed_at_ <= kHandleWait) return;
    closed_at_ = 0;
    open_ = false;  // closing elsewhere then sweeping through the console must not catch
    // The tracked controller supplies steering from this first physical grip position.
    const auto at = hands.grips[1]->position;
    if (!handle || !OnLever(at, *handle)) return;
    centre_ = at_ = at;
    settles_ = follows_ = {};
    Allow(settles_, -kSettles, pad.time + kSettlesMs);  // the right hand, so towards the body is to the left
    seen_at_ = pad.time;
    steering_ = 0;
    thumb_ = catching_ = false;
    click_ = true;
}

void TruckLever::Drive(core::PadSample& pad, const core::GripSample& hands, const ControllerFrame& frame, bool duplicate,
                       std::optional<core::Vec3> handle, bool takes) {
    if (!centre_) {
        if (takes) Take(pad, hands, frame, duplicate, handle);
        if (!centre_) return;
    }
    const auto& right = frame.input.right;
    // A controller that went away reports an open hand. Only one that is there can say so.
    if (right.active && (right.squeeze_inactive || !(right.squeeze > kLeverLetGo && right.squeeze <= 1))) {
        const bool open = !right.squeeze_inactive && right.squeeze >= 0 && right.squeeze <= kLeverLetGo;
        LetGo(open ? "open_hand" : "no_grip_button");
        open_ = open && !duplicate && hands.grips[1] && !(hands.paused & 2u);
        last_ = open_ ? pad.time : 0;
        return;
    }
    const bool seen = right.active && hands.grips[1] && !(hands.paused & 2u);
    Miss(pad.time);
    if (!centre_) return;
    if (duplicate) {
        pad.sticks.left = {Axis(steering_), 0};  // the game took the first sample of this tick
        return;
    }
    const float passed = static_cast<float>(std::min<std::uint64_t>(pad.time - std::min(last_, pad.time), 50));
    last_ = pad.time;
    if (seen) {
        seen_at_ = pad.time;
        at_ = hands.grips[1]->position;
        if (at_.x - centre_->x > kSettles) settles_ = {};  // whoever has steered to the right has settled
        Spend(settles_, pad.time);
        Spend(follows_, pad.time);
    }
    const float x = pad.sticks.left.x / 32767.f, y = pad.sticks.left.y / 32767.f;
    if (thumb_ || std::hypot(x, y) > kThumbPush) {
        thumb_ = std::hypot(x, y) > kThumbRest;
        steering_ = std::clamp(x, -1.f, 1.f);
        catching_ = true;
        if (thumb_) return;
    }
    float wanted = steering_;
    if (seen) {
        wanted = StickFor(HandSteer(at_.x - centre_->x));
    } else if (pad.time - seen_at_ > kLeverKeeps) {
        wanted = 0;
        catching_ = true;
    }
    // After the thumb or a lost hand the steering goes to the hand instead of jumping there.
    const float step = catching_ ? passed / kLockMs : 2.f;
    if (std::abs(wanted - steering_) <= step) {
        steering_ = wanted;
        if (seen) catching_ = false;
    } else steering_ += std::copysign(step, wanted - steering_);
    pad.sticks.left = {Axis(steering_), 0};
}

}  // namespace xr
