#include "xr/grenade_grip.h"

#include "core/grenade_state.h"

namespace xr {
namespace {

constexpr float kOpen = .4f, kClosed = .6f;
constexpr std::uint8_t kReleased = 16, kPressed = 30;
constexpr std::uint64_t kTogetherMs = 150;  // a pull this long before the aim still belongs to it
// How long the game may take to raise the grenade and start on the throw. It answers a hand already aiming in one tick.
constexpr std::uint64_t kStartMs = 800;
// The grenade left the hand 360 to 390 ms after the game started on it, in simulator run S018.
constexpr std::uint64_t kLeaveMs = 800;
constexpr std::uint64_t kBlinkMs = 100;  // replies that miss the throw for less than this do not end it
constexpr std::uint64_t kUnseenMs = 500;     // a hand out of sight for less keeps its grip
constexpr std::uint64_t kLastStrokeMs = 100;  // and its stroke, if it opens there this soon
constexpr std::uint64_t kBlindMs = 250;  // without replies, the time given to the aim and then to the press
// Aim and fire that both went down within 15 frames of a sixtieth are the game's gesture to brace, at the longest that its
// option allows (0xFC2800). One update of the game and a late reply come on top.
constexpr std::uint64_t kBraceMs = 300;

}  // namespace

void GrenadeGrip::Apply(std::string_view arms, const HandInput& right, bool ready, bool immersive, core::PadSample& pad) {
    const auto says = [&](std::string_view what) { return arms.find(what) != arms.npos; };
    const bool needs_pin = immersive && says("\"grenade_pin\": true");
    if (!throw_ && needs_pin != needs_pin_) {
        ForgetHand();  // a switch or a different item cannot inherit a stroke
        needs_pin_ = needs_pin;
    }
    auto& keys = pad.keys;
    if (!trigger_open_ && ready && keys.right_trigger <= kReleased) trigger_open_ = true;
    if (!trigger_open_) keys.right_trigger = 0;
    const bool pulled = Pulled(pad.time, keys.right_trigger);
    if (immersive) {
        keys.left_trigger = Holds(pad.time) ? 255 : 0;
        keys.right_trigger = 0;
        // With the grenade raised the press need not wait for the game to say that it has the swing, which cost one of its frames, 37 ms in
        // his session of 23 December 2026. The swing goes out with this very press, and the game asks for it two frames later at the least.
        if (!throw_ && ready && release_ && release_->Fresh(pad.time) &&
            (says("\"grenade_swing\": true") || says("\"grenade_aimed\": true")))
            throw_ = Throw{pad.time, pad.time, pad.time, true};
    } else {
        const bool grip = Aiming(ready, right);
        if (grip) keys.left_trigger = 255;
        if (keys.left_trigger > kPressed && down_) {
            if (pulled && !throw_) throw_ = Throw{pad.time, pad.time, pad.time};
            spent_ = true;
        }
        if (spent_) keys.right_trigger = 0;
    }
    Step(pad.time, Reply{says("\"grenade_aimed\": true"), says("\"grenade_throwing\": true")}, keys);
    Aimed(pad.time, keys.left_trigger);
}

void GrenadeGrip::Continue(core::PadSample& pad) {
    Pulled(pad.time, pad.keys.right_trigger);
    if (down_) spent_ = true;
    pad.keys.left_trigger = pad.keys.right_trigger = 0;
    Step(pad.time, {}, pad.keys);
    Aimed(pad.time, pad.keys.left_trigger);
}

bool GrenadeGrip::Follow(std::uint64_t now, bool answers, bool tracked) {
    if (!answers) seen_.reset();
    else if (tracked) seen_ = now;
    return answers && (tracked || Waits(now));
}

bool GrenadeGrip::Waits(std::uint64_t now) const {
    return seen_ && now >= *seen_ && now - *seen_ <= kUnseenMs && (held_ || release_);
}

void GrenadeGrip::Pause(const HandInput& right, bool immersive, core::PadSample& pad) {
    auto& keys = pad.keys;
    if (Pulled(pad.time, keys.right_trigger)) down_ = pad.time;
    keys.right_trigger = 0;
    if (immersive) keys.left_trigger = Holds(pad.time) ? 255 : 0;
    else if (Aiming(true, right)) keys.left_trigger = 255;
    Aimed(pad.time, keys.left_trigger);
}

void GrenadeGrip::Aimed(std::uint64_t now, std::uint8_t left) {
    const bool broken = aim_ && (now < aim_seen_ || now - aim_seen_ >= core::PadLease::sample_lifetime);
    if (left <= kPressed) aim_.reset();
    else if (!aim_ || broken) aim_ = now;
    aim_seen_ = now;
}

void GrenadeGrip::Release(core::Swing swing, const core::HeadSample& eyes) {
    if (eyes.rotation) swing.velocity = core::TowardsLook(swing.velocity, *eyes.rotation);
    release_ = swing;
}

void GrenadeGrip::Unseen(std::uint64_t now, const core::HeadSample& eyes, float grip) {
    motion_ = {};  // no stroke is measured across the gap
    sample_.reset();
    if (grip <= kOpen) open_ = true;
    if (held_ && grip <= kOpen && !throw_ && last_ && now >= last_->at.game && now - last_->at.game <= kLastStrokeMs) {
        auto stroke = last_->before;
        stroke.Sample(last_->at.game, last_->hand, false, last_->at.pose, last_->head);
        if (auto swing = stroke.Pending(last_->at.game)) {
            swing->tick = now;
            Release(*swing, eyes);
        }
    }
    held_ = open_ && grip > (held_ ? kOpen : kClosed);
    if (!held_) last_.reset();
}

std::optional<core::Swing> GrenadeGrip::Track(std::uint64_t now, std::uint64_t located, const std::optional<core::Pose>& hand,
                                              const core::HeadSample& eyes, bool ready, bool steady, float grip,
                                              const std::optional<core::GrenadePin::Hand>& left) {
    const auto& head = eyes.position;
    const bool paused = !hand && Waits(now);
    if (!ready || !(hand || paused) || !(grip >= 0 && grip <= 1)) {
        ForgetHand();
        return {};
    }
    // The motion starts over on a new grip. A throw already asked for still owns its velocity until the game reads it.
    if (release_ && !(throw_ ? release_->Pending(now) : release_->Fresh(now))) release_.reset();
    const bool preparing = needs_pin_ && !throw_ && !release_;
    if (preparing && (!steady || !hand || !left || !(left->grip >= 0 && left->grip <= 1))) {
        ForgetHand();  // an unseen opening never counts as a throw with the optional pin
        return {};
    }
    if (paused) {
        Unseen(now, eyes, grip);
        return release_;
    }
    constexpr std::uint64_t kTrackingGapMs = 75;
    if (sample_ && (now < sample_->game || now - sample_->game > kTrackingGapMs ||
                    located < sample_->pose || located - sample_->pose > kTrackingGapMs)) ForgetHand();
    sample_ = Sample{now, located};
    if (grip <= kOpen) open_ = true;
    if (!open_) return {};
    const bool was_held = held_;
    held_ = grip > (held_ ? kOpen : kClosed);
    if (preparing) {
        if (held_ && pin_.Follow(located, hand->position, *left)) pin_click_ = true;
        const bool allowed = pin_.pulled();
        if (!held_) pin_ = {};  // letting go slowly cancels too, so the next grenade needs its own pull
        if (!allowed) {
            motion_ = {};  // no speed from reaching for the pin may enter the throw
            last_.reset();
            return {};
        }
    }
    if (!steady) motion_ = {};
    if (steady && held_) last_ = Held{motion_, {now, located}, *hand, head};
    else last_.reset();
    if (steady) motion_.Sample(now, hand, held_, located, head);
    if (was_held && !held_ && !throw_) {
        if (const auto swing = motion_.Pending(now); swing && swing->tick == now) Release(*swing, eyes);
    }
    return release_;
}

void GrenadeGrip::ForgetHand() {
    pin_ = {};
    pin_click_ = false;
    motion_ = {};
    sample_.reset();
    last_.reset();
    open_ = held_ = false;
    if (!throw_) release_.reset();
}

bool GrenadeGrip::Aiming(bool ready, const HandInput& right) {
    if (!ready || right.squeeze_inactive || !(right.squeeze >= 0 && right.squeeze <= 1)) return open_ = held_ = false;
    if (right.squeeze <= kOpen) open_ = true;
    return held_ = open_ && right.squeeze > (held_ ? kOpen : kClosed);
}

bool GrenadeGrip::Pulled(std::uint64_t now, std::uint8_t trigger) {
    if (trigger <= kReleased) {
        down_.reset();
        spent_ = false;
    } else if (trigger > kPressed && !down_) down_ = now;
    return down_ && !spent_ && now - *down_ <= kTogetherMs;
}

void GrenadeGrip::Step(std::uint64_t now, std::optional<Reply> reply, core::PadKeys& keys) {
    if (!throw_) return;
    auto& t = *throw_;
    const auto end = [&] {
        if (t.swung) keys.left_trigger = held_ ? 255 : 0;
        throw_.reset();
        release_.reset();
    };
    // The game drops a pad this old by itself, and the aim with it.
    if (now < t.stepped || now - t.stepped >= core::PadLease::sample_lifetime) return end();
    t.stepped = now;
    const bool blind = !reply && now - t.heard > kBlindMs;
    if (reply) t.heard = now;
    const bool braces = t.swung && (!aim_ || now - *aim_ < kBraceMs);
    if (!t.pressed && !braces && ((reply && reply->aimed) || blind)) {
        t.pressed = t.heard = now;
    } else if (t.pressed && ((reply && reply->throwing) || (blind && !t.taken))) {
        if (!t.taken) t.taken = now;
        t.seen = now;
    } else if (t.swung && t.pressed && !t.taken && reply && !reply->aimed) {
        return end();  // the game has left the aim, and there fire puts the grenade away
    }
    if (t.taken ? now - *t.taken > kLeaveMs || (reply && !reply->throwing && now - t.seen > kBlinkMs) : now - t.asked > kStartMs)
        return end();
    keys.left_trigger = 255;
    keys.right_trigger = t.pressed && !t.taken ? 255 : 0;
}

}  // namespace xr
