// Both arms spread to the sides, as on a tightrope, do what holding both straps does.
//
//   - On the move the player can brace before a warning. Standing still he needs the warning, so he can stretch.
//   - Held straps end that word. So once begun it goes on for as long as the arms are out: with his spread for five seconds they
//     were taken and let go five times (session S024, voice 36:51).
//   - In his four recordings of 23 December 2026, 76 minutes, both hands were never farther out than 35 cm at once. One alone
//     reached 62 cm. So 45 cm on both sides is no other move of his.
//   - Wide hands on their way up to a jump can take longer than kSettleMs to pass, but keep rising.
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
    static constexpr float kRise = .12f;  // one metre a second over the settling time
    static constexpr float kLow = -.50f, kHigh = .10f, kAhead = .35f, kTilt = .35f, kMore = .08f;  // the last: forgiven once they are out
    static constexpr std::uint64_t kSettleMs = 120, kLostMs = 300, kSteadyMs = 600;

    // A warning can arrive just before the arms come up. A step has no such grace period.
    bool Follow(std::uint64_t now, const std::optional<Pose>& head, const std::optional<FloorAxes>& axes, const SignHands& hands, bool falls,
                bool moving, bool allowed) {
        if (!allowed || now < last_) *this = {};
        last_ = now;
        if (!allowed) return false;
        if (falls) fell_ = now;
        const bool warned = fell_ && now - *fell_ <= kSteadyMs;
        if (!holding_ && !moving && !warned) {
            since_.reset();
            return false;
        }
        if (Spread(head, axes, hands, warned)) {
            const float up = std::min(hands[0].grip->position.y, hands[1].grip->position.y) - head->position.y;
            if (!since_ || (!holding_ && !warned && up > began_at_ + kRise)) {
                since_ = now;
                began_at_ = up;
            }
            seen_ = now;
        } else if (!holding_ || Seen(hands) || now - seen_ > kLostMs) {
            since_.reset();
        }
        return holding_ = since_ && now - *since_ >= kSettleMs;
    }
    bool spreading() const { return since_.has_value(); }
    bool holding() const { return holding_; }

private:
    static bool Seen(const SignHands& hands) { return hands[0].grip && hands[1].grip; }
    bool Spread(const std::optional<Pose>& head, const std::optional<FloorAxes>& axes, const SignHands& hands, bool warned) const {
        if (!head || !axes || !Seen(hands)) return false;
        // Pulling the backpack off can finish just as wide, but with both grips closed.
        if (!warned && !std::ranges::all_of(hands, [](const SignHand& h) { return h.curl.grip <= .4f && h.curl.index <= .4f; })) return false;
        const float more = holding_ ? kMore : 0;
        const std::array at{PlaceOf(*head, *axes, hands[0].grip->position, 0), PlaceOf(*head, *axes, hands[1].grip->position, 1)};
        return std::abs(at[0].up - at[1].up) <= kTilt + more && std::ranges::all_of(at, [&](const FromEyes& hand) {
            // A hand reaching behind the hip for the cargo list must come clear of the brace.
            const float out = holding_ && hand.ahead >= -.14f ? kStaysOut : kOut;
            return hand.out >= out && hand.up >= kLow - more && hand.up <= kHigh + more && std::abs(hand.ahead) <= kAhead + more;
        });
    }

    std::optional<std::uint64_t> fell_, since_;
    std::uint64_t last_ = 0, seen_ = 0;
    float began_at_ = 0;  // height of the lower hand when the arms first spread
    bool holding_ = false;
};

}  // namespace core
