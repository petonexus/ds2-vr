// Recognizes an intentional pull for one shoulder strap from tracked room-scale poses.
#pragma once

#include "core/body_request.h"

namespace core {

// Where a hand on a strap is, in metres from the eyes: up, ahead of them and out to its own side. In session S017 he
// closed his hands on the straps 14 to 32 cm below the eyes, 7 to 20 cm out, and level with them or up to 7 cm behind.
// The ear is higher, the mouth nearer to the middle, and a hand that reaches for the load on the back farther behind. Lower down
// the hand has to be in front: beside the body there it hangs, or closes to run.
inline bool StrapThere(float up, float ahead, float out) {
    const bool high = up >= -.34f;
    return up >= -.56f && up <= -.12f && ahead >= (high ? -.10f : .075f) && ahead <= .29f && out >= (high ? .06f : .09f) && out <= .34f;
}

class StrapPull {
public:
    bool Uses() const { return state_ == State::Caught || state_ == State::Pulling; }
    bool Requested() const { return state_ == State::Pulling; }

    void Check(HandUse hand) {
        if (hand != HandUse::Free && !(Requested() && hand == HandUse::Strap)) *this = {};
    }

    // For a repeated sample that sees the hand open: it ends a pull, and it does not spend an opening.
    void LetGo() {
        if (Uses()) *this = {};
    }

    void Track(std::uint64_t now, const Pose& head, Vec3 at, float grip, HandUse hand, std::size_t side) {
        Check(hand);
        if (!(grip >= 0 && grip <= 1) || !std::isfinite(Length(at))) {
            *this = {};
            return;
        }
        if (last_ && (now <= last_ || now - last_ > 75)) *this = {};
        last_ = now;
        if (hand != HandUse::Free && !(Requested() && hand == HandUse::Strap)) return;
        if (grip <= .35f) {
            state_ = hand == HandUse::Free ? State::Open : State::Blocked;
            return;
        }
        const auto offset = at - head.position;
        if (state_ == State::Open && grip >= .75f) {
            state_ = State::Blocked;
            auto forward = Rotate(head.orientation, {0, 0, -1});
            forward.y = 0;
            const auto horizontal = Length(forward);
            if (!(horizontal >= .7f)) return;
            forward = forward * (1.f / horizontal);
            const auto depth = Dot(offset, forward);
            const auto across = Dot(offset, Cross(forward, {0, 1, 0})) * (side ? 1.f : -1.f);
            if (StrapThere(offset.y, depth, across)) {
                state_ = State::Caught;
                origin_ = previous_ = offset;
                caught_at_ = now;
            }
            return;
        }
        if (!Uses()) return;
        const auto delta = offset - origin_;
        if (grip < .6f || delta.y > .045f || delta.y < -.30f ||
            std::hypot(delta.x, delta.z) > .10f || Length(offset - previous_) > .12f ||
            (state_ == State::Caught && now - caught_at_ > 700)) {
            state_ = State::Blocked;
            return;
        }
        previous_ = offset;
        if (delta.y <= -.08f && now - caught_at_ >= 60) state_ = State::Pulling;
    }

private:
    enum class State { Blocked, Open, Caught, Pulling };
    State state_ = State::Blocked;
    Vec3 origin_, previous_;
    std::uint64_t last_ = 0, caught_at_ = 0;
};

}  // namespace core
