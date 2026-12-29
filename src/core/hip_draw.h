// One upward pull from the right hip requests the same equipment recall as a short Y.
#pragma once

#include <cmath>
#include <optional>

#include "core/grip_sample.h"
#include "core/world_buttons.h"

namespace core {

class HipDraw {
public:
    // Whether a right hand here is at the holster, for a head that does not look far down or up.
    static bool AtHip(const Pose& head, Vec3 hand) {
        const auto front = FrontOf(head);
        if (!front) return false;
        const auto d = hand - head.position;
        const float side = Dot(d, Cross(*front, {0, 1, 0})), ahead = Dot(d, *front);
        return d.y >= -.92f && d.y <= -.52f && side >= .16f && side <= .43f && ahead >= -.14f && ahead <= .13f;
    }
    void Cancel() { open_ = false; start_.reset(); until_ = 0; }
    // From the closed hand at the hip until the gun can be out. The same hand going on forward is aiming, not punching.
    bool Drawing(std::uint64_t now) const { return start_ || (drawn_ && now - *drawn_ < 600); }

    // The hands are not free yet: the closed hand that has pulled keeps asking.
    void Wait(std::uint64_t now) { if (now < until_) until_ = drawn_.emplace(now) + kPulseMs; }

    // Use tracked metres before body turns. Both triggers and the other grip must stay released.
    bool Press(std::uint64_t now, const Pose& head, const GripSample& hands) {
        const auto reject = [&] { Cancel(); return false; };
        const auto elapsed = now > last_ ? now - last_ : 0;
        last_ = now;
        if (!elapsed || elapsed > 75) Cancel();
        if (!hands.grips[0] || !hands.grips[1] || !(hands.curls[0].grip <= .35f) ||
            !(hands.curls[0].index < .1f && hands.curls[1].index < .1f)) return reject();
        const auto hand = hands.grips[1]->position;
        const auto pressure = hands.curls[1].grip;
        if (!(pressure >= 0 && pressure <= 1 && std::isfinite(Length(hand - head.position)))) return reject();
        if (now < until_) return true;
        if (pressure <= .35f) {
            start_.reset();
            open_ = true;
            return false;
        }
        if (!start_) {
            if (!open_ || pressure < .75f) return false;
            open_ = false;
            if (!AtHip(head, hand)) return false;
            start_ = Start{now, head.position, *FrontOf(head), hand, hand};
            return false;
        }
        auto& s = *start_;
        if (pressure < .60f || now - s.time > 850 || Length(head.position - s.head) > .12f ||
            hand.y < s.last.y - .035f || Length(hand - s.last) > .12f) return reject();
        if (hand.y > s.last.y + .003f) ++s.rises;
        s.last = hand;
        const auto delta = hand - s.hand;
        const float ahead = Dot(delta, s.front);
        if (ahead < -.055f || std::abs(Dot(delta, Cross(s.front, {0, 1, 0}))) > .17f) return reject();
        if (now - s.time < 140 || s.rises < 3 || delta.y < .20f || ahead < .14f) return false;
        start_.reset();
        until_ = now + kPulseMs;
        drawn_ = now;
        return true;
    }

private:
    static std::optional<Vec3> FrontOf(const Pose& head) {
        auto front = Rotate(head.orientation, {0, 0, -1});
        front.y = 0;
        const float length = Length(front);
        return length >= .75f && length <= 1.01f ? std::optional(front * (1.f / length)) : std::nullopt;
    }
    struct Start {
        std::uint64_t time;
        Vec3 head, front, hand, last;
        unsigned rises = 0;
    };
    std::optional<Start> start_;
    std::optional<std::uint64_t> drawn_;
    std::uint64_t last_ = 0, until_ = 0;
    bool open_ = false;
};

}  // namespace core
