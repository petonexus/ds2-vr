// Beside a piece on a ride the game shows its button low in the picture, where a rider who looks ahead does not see it. So a hand
// feels it, once for each piece: the one on that side, which is also the one that the game takes the piece with.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

class RidePiece {
public:
    // The game writes its offer anew, so a look misses it now and then. Two pieces that lie together take turns in it.
    static constexpr std::uint64_t kGapMs = 240, kAgainMs = 600;
    static constexpr float kSame = .30f, kSide = .10f;  // metres: a piece lies still, and nearly ahead it has no side

    // `at` is the place of the offered piece in the world, `right` how far it lies to the rider's right. The hand that is to feel it
    // now: 0 left, 1 right.
    std::optional<std::size_t> Follow(std::uint64_t now, const std::optional<Vec3>& at, float right) {
        if (!at || !std::isfinite(Length(*at)) || !std::isfinite(right)) return {};
        const std::size_t side = right > 0;
        if (at_ && now - seen_ <= kGapMs && Length(*at - *at_) <= kSame && (side == side_ || std::abs(right) < kSide)) {
            seen_ = now;
            return {};
        }
        if (told_ && now - *told_ < kAgainMs) return {};  // the next look asks again
        at_ = at;
        side_ = side;
        seen_ = now;
        told_ = now;
        return side;
    }

private:
    std::optional<Vec3> at_;
    std::size_t side_ = 0;
    std::uint64_t seen_ = 0;
    std::optional<std::uint64_t> told_;
};

// A fresh, exclusive pickup offer for a board rider. The longer-lived vibration hint cannot authorize a press.
struct BoardPiece {
    std::uint64_t visit;
    std::uint32_t ticket;
    Vec3 at;
    std::size_t side;
};

class BoardReach {
public:
    // The offered hand, relative to the eyes in tracking space. A closed hand passing a case never grabs it.
    bool Follow(std::uint64_t now, const BoardPiece& piece, Vec3 hand, float grip) {
        constexpr std::uint64_t kGapMs = 100, kPickupMs = 120;
        const float out = piece.side ? hand.x : -hand.x;
        if (!piece.visit || !piece.ticket || piece.side > 1 || !std::isfinite(Length(piece.at)) ||
            !(grip >= 0 && grip <= 1 && out >= .20f && hand.y <= -.40f && hand.z <= .16f && Length(hand) <= 1.25f)) {
            *this = {};
            return false;
        }
        if (now < last_ || now - last_ > kGapMs || piece.visit != target_.visit || piece.ticket != target_.ticket ||
            piece.side != target_.side || Length(piece.at - target_.at) > RidePiece::kSame) {
            *this = {};
            target_ = piece;
        }
        last_ = now;
        if (pressed_ && now - *pressed_ < kPickupMs) return true;
        if (pressed_) {  // publish a neutral sample before another squeeze can begin
            pressed_.reset();
            open_ = grip <= .35f;
            return false;
        }
        if (grip <= .35f) open_ = true;
        if (!open_ || grip < .65f) return false;
        open_ = false;
        pressed_ = now;
        return true;
    }

private:
    BoardPiece target_{};
    std::optional<std::uint64_t> pressed_;
    std::uint64_t last_ = 0;
    bool open_ = false;
};

}  // namespace core
