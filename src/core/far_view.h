// Looking far without a gun: the circle of the scope (core/scope_view.h), turned by the head. It opens from the wheel and stays until
// he touches a control, or for as long as a closed hand is held before the eyes as one holds a spyglass.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/pose.h"

namespace core {

// An empty hand that closes before the eyes, and stays there.
//
//   - The place is fixed to the head and lies above the mouth's (core/mouth_breath.h) and ahead of the ears' (core/ear_pad.h). In 76
//     minutes of his play on 23 December 2026 (four runs) a hand closed 51 times within 26 cm of a point just before the eyes: the
//     highest 7 cm below them, in the guard, and those that held the breath 12 cm and more. None closed in here.
//   - The hand has to be open there first. One that arrives closed holds something, or strikes.
//   - Two hands beside each other are the guard, and look at nothing.
//   - The headset sees this hand badly. While its grip is still pressed it may be gone for longer than at the mouth.
class FistAtEye {
public:
    struct Hand {
        std::optional<Pose> grip;  // in the same space as the head
        float squeeze = 0;         // 0 to 1
        bool free = false;         // the game says it holds nothing, and nothing is near to take
    };
    static constexpr std::uint64_t kDwellMs = 150, kLostMs = 1500;

    // Once per frame. True while he looks through a hand.
    bool Follow(const std::optional<Pose>& head, const std::array<Hand, 2>& hands, bool allowed, std::uint64_t now) {
        if (!allowed) {
            sides_ = {};
            return false;
        }
        const bool pair = hands[0].grip && hands[1].grip && Length(hands[0].grip->position - hands[1].grip->position) <= kPair;
        for (std::size_t side = 0; side < 2; ++side) {
            auto& state = sides_[side];
            const auto& hand = hands[side];
            if (now < state.seen || !(hand.squeeze >= 0 && hand.squeeze <= 1)) state = {};
            if (!head || !hand.grip) {
                state.ready = false;
                if (now - state.seen > kLostMs || hand.squeeze < kOpens) state.holding = false;
                continue;
            }
            state.seen = now;
            const auto at = Rotate(Conjugate(head->orientation), hand.grip->position - head->position);
            if (state.holding) {
                const bool guard = pair && hands[1 - side].squeeze >= kCloses && now - state.began < kGuardMs;
                state.holding = hand.squeeze >= kOpens && Before(at, kSpare) && !guard;
                continue;
            }
            if (hand.squeeze <= kOpen) state.ready = hand.free && Before(at, 0);
            state.ready = state.ready && Before(at, 0);
            if (state.ready && hand.squeeze >= kCloses) state = {!pair, false, now, now};
        }
        return looks(0, now) || looks(1, now);
    }
    // From the frame in which it closes there. Its grip and its trigger are nothing else then.
    bool holds(std::size_t side) const { return sides_[side].holding; }

private:
    static constexpr float kPair = .30f, kSpare = .06f;            // metres
    static constexpr float kOpen = .35f, kCloses = .6f, kOpens = .4f;  // of the grip's travel
    static constexpr std::uint64_t kGuardMs = 400;
    // The palm in the axes of the head, from the middle between the eyes. The headset itself fills the first ten centimetres.
    static bool Before(Vec3 at, float spare) {
        return std::abs(at.x) < .11f + spare && at.y > -.055f - spare && at.y < .10f + spare && at.z < -.05f + spare && at.z > -.30f - spare;
    }
    bool looks(std::size_t side, std::uint64_t now) const { return sides_[side].holding && now - sides_[side].began >= kDwellMs; }
    struct Side {
        bool holding = false, ready = false;
        std::uint64_t seen = 0, began = 0;
    };
    std::array<Side, 2> sides_{};
};

// When the circle is open, whichever way it was asked for.
class FarView {
public:
    static constexpr std::uint64_t kMissMs = 200;  // a frame or two without the world does not close it

    void Choose() { chosen_ = true, rested_ = false; }  // in the wheel

    // Once per frame. `may`: he stands in the world with his own eyes, and looks through no gun. `pressed`: a button, a grip or a
    // trigger is down. `walks`: the left stick is pushed.
    bool Follow(const std::optional<Pose>& head, const std::array<FistAtEye::Hand, 2>& hands, bool may, bool pressed, bool walks,
                std::uint64_t now) {
        if (may) seen_ = now;
        const bool here = now >= seen_ && now - seen_ <= kMissMs;
        if (!here) chosen_ = false;
        looks_ = fist_.Follow(head, hands, here, now);
        if (!pressed) swallows_ = false;
        if (chosen_) {
            // The hand that chose it in the wheel is still closed.
            if (!pressed && !walks) rested_ = true;
            else if (rested_) chosen_ = false, swallows_ = pressed;
        }
        return open();
    }
    bool open() const { return chosen_ || looks_; }
    bool chosen() const { return chosen_; }  // open from the wheel, so a control closes it
    // Every control is dead while it is open from the wheel, and so is the press that closes it, until it is let go.
    bool mutes() const { return chosen_ || swallows_; }
    bool holds(std::size_t side) const { return fist_.holds(side); }  // this hand is at the eyes, and does nothing else

private:
    FistAtEye fist_;
    bool chosen_ = false, rested_ = false, looks_ = false, swallows_ = false;
    std::uint64_t seen_ = 0;
};

}  // namespace core
