// Holding the breath by covering the mouth: a hand in front of it closes its grip, and the breath is held until the grip opens
// or the hand goes. What the game gets for it is in core/breath_press.h.
//
//   - The spot is fixed to the head, so it turns, tilts and crouches with it. It is apart from the ears, the shoulders, the
//     chest and the hip, and a hand has to be nearly at the lips to enter it.
//   - The hand has to be open and empty there, and then close. One that arrives closed is holding or reaching for something.
//     The index finger may close before the others, and then the game already has that hand pull at its strap.
//   - Two hands beside each other there are the guard (core/forearm_guard.h), and hold no breath. One of them may close a little
//     before the other. Once the breath is held the other hand may do as it likes.
//   - The left stick has no say. The player may creep with the breath held, as in the game.
//   - A hand this near the headset is often out of its cameras' sight, so a short loss keeps the breath. A longer one ends it,
//     and so does everything that takes the player out of the walk. After either the hand has to open and close again.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

class MouthBreath {
public:
    struct Hand {
        std::optional<Pose> grip;  // in the frame of the head
        float squeeze = 0;         // 0 to 1
        bool free = false;         // the game says it holds nothing, and nothing is near to take
        bool pulls = false;        // the game says that it is at its strap, which is what its trigger does
    };
    static constexpr std::uint64_t kLostMs = 200, kSecondMs = 400;  // the game begins to hold the breath after 400 ms

    // Once per frame. `allowed` is false whenever the game does not take the breath now. True while the breath is to be held.
    bool Follow(const std::optional<Pose>& head, const std::array<Hand, 2>& hands, bool allowed, std::uint64_t now) {
        const bool pair = hands[0].grip && hands[1].grip && Length(hands[0].grip->position - hands[1].grip->position) <= kPair;
        for (std::size_t side = 0; side < 2; ++side) {
            auto& state = sides_[side];
            const auto& hand = hands[side];
            if (!allowed || now < state.seen) state = {};
            if (!allowed) continue;
            if (!head || !hand.grip || !std::isfinite(hand.squeeze)) {
                state.ready = false;
                if (now - state.seen > kLostMs) state.holding = false;
                continue;
            }
            state.seen = now;
            const auto at = Rotate(Conjugate(head->orientation), hand.grip->position - head->position);
            const float away = Length(at - kMouth);
            if (state.holding) {
                const bool guard = pair && hands[1 - side].squeeze >= kCloses && now - state.began < kSecondMs;
                if (away <= kLeave && hand.squeeze >= kOpens && !guard) continue;
                state.holding = false;
            }
            if (hand.squeeze <= kOpen) state.ready = hand.free || (state.ready && hand.pulls);
            state.ready = state.ready && away < kEnter;
            if (state.ready && hand.squeeze >= kCloses) state = {!pair, false, now, now};
        }
        return holds(0) || holds(1);
    }
    // This hand covers the mouth, from the frame in which it closes there. Its grip and its trigger are nothing else then.
    bool holds(std::size_t side) const { return sides_[side].holding; }

private:
    // Metres in the axes of the head (+X right, +Y up, -Z forward) from the middle between the eyes, to the palm of a closed
    // hand with a controller in front of the lips.
    static constexpr Vec3 kMouth{0, -0.09f, -0.09f};
    static constexpr float kEnter = 0.10f, kLeave = 0.16f;
    static constexpr float kPair = 0.30f;  // between two hands that make one block, as the guard has it
    static constexpr float kOpen = 0.35f, kCloses = 0.6f, kOpens = 0.4f;  // of the grip's travel
    struct Side {
        bool holding = false, ready = false;
        std::uint64_t seen = 0, began = 0;
    };
    std::array<Side, 2> sides_{};
};

}  // namespace core
