// Both arms spread to the sides, as on a tightrope, while the player loses his balance: they do what holding both straps does.
//
//   - Only the game says that he loses his balance. Without that this never begins, so somebody who stretches does nothing.
//   - Held straps end that word. So once begun it goes on for as long as the arms are out: with his spread for five seconds they
//     were taken and let go five times (session S024, voice 36:51).
//   - In his four recordings of 23 December 2026, 76 minutes, both hands were never farther out than 35 cm at once. One alone
//     reached 62 cm. So 45 cm on both sides is no other move of his.
//   - Hands on their way up to a jump pass by faster than kSettleMs, and end higher.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/hand_signs.h"

namespace core {

class OpenArms {
public:
    static constexpr float kOut = .45f, kStaysOut = .38f;  // metres from the eyes to each side
    static constexpr float kLow = -.50f, kHigh = .10f, kAhead = .35f, kTilt = .35f, kMore = .08f;  // the last: forgiven once they are out
    static constexpr std::uint64_t kSettleMs = 120, kLostMs = 300, kSteadyMs = 600;

    // Once a frame. `falls` is the game's word that he loses his balance. True while both straps are to be held: until the arms come in.
    bool Follow(std::uint64_t now, const std::optional<Pose>& head, const std::optional<FloorAxes>& axes, const SignHands& hands, bool falls,
                bool allowed) {
        if (!allowed || now < last_) *this = {};
        last_ = now;
        if (!allowed) return false;
        if (falls) fell_ = now;
        if (!holding_ && (!fell_ || now - *fell_ > kSteadyMs)) {
            since_.reset();
            return false;
        }
        if (Spread(head, axes, hands)) {
            if (!since_) since_ = now;
            seen_ = now;
        } else if (!holding_ || Seen(hands) || now - seen_ > kLostMs) {
            since_.reset();
        }
        return holding_ = since_ && now - *since_ >= kSettleMs;
    }
    bool holding() const { return holding_; }

private:
    static bool Seen(const SignHands& hands) { return hands[0].grip && hands[1].grip; }
    bool Spread(const std::optional<Pose>& head, const std::optional<FloorAxes>& axes, const SignHands& hands) const {
        if (!head || !axes || !Seen(hands)) return false;
        const float more = holding_ ? kMore : 0;
        const std::array at{PlaceOf(*head, *axes, hands[0].grip->position, 0), PlaceOf(*head, *axes, hands[1].grip->position, 1)};
        return std::abs(at[0].up - at[1].up) <= kTilt + more && std::ranges::all_of(at, [&](const FromEyes& hand) {
            return hand.out >= (holding_ ? kStaysOut : kOut) && hand.up >= kLow - more && hand.up <= kHigh + more && std::abs(hand.ahead) <= kAhead + more;
        });
    }

    std::optional<std::uint64_t> fell_, since_;
    std::uint64_t last_ = 0, seen_ = 0;
    bool holding_ = false;
};

}  // namespace core
