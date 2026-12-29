// The last bar of a ladder with rock before it. The game knows no way off there and offers only its jump. Both closed hands that come
// down together take it, straight at the ladder, and the stick goes that way until he has landed or hangs on the ladder again.
//
// From the maintainer's headset session S010: from 23:02 to 23:26 of the recording both hands came down by 15 to 60 cm ten
// times at the last bar, and the game refused each time. "When I make the movements down, he should jump." With the button he jumped
// four times: three times straight ahead and back onto the ladder, and once a little to the left and down the rock. So the hands look
// after the way.
//
// In those pulls, and in three of S009, one hand was at 15 cm no more than .1 s after the other. Where he stepped from bar to
// bar with both closed it was 1 s and more. So a hand that the other does not follow at once starts again from where it is.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

#include "core/grip_sample.h"
#include "core/head_moves.h"
#include "core/ladder_hold.h"

namespace core {

class LadderTop {
public:
    static constexpr float kUnder = 2.75f;  // metres from the player up to the end: any step from here is the way off (0xFCA910)
    static constexpr float kPull = .15f;    // that both hands come down along the ladder
    static constexpr std::uint64_t kTogetherMs = 400;  // from the first hand's 15 cm to the other's
    static constexpr float kFacing = .5f;   // of the way he looks: 60 degrees off the ladder, and the jump would go past it
    static constexpr std::uint64_t kAnswerMs = 900;  // the game says no only once a pull has pushed the stick
    static constexpr std::uint64_t kPressMs = 150, kAirMs = 600;  // he was back on the ladder 0.5 s after each jump

    struct Stick { float across = 0, ahead = 0; };

    void Interrupt() { *this = {}; }

    // Every frame on a ladder, with hands, head and ladder in one frame. `refused`: the game has just said that there is no way off.
    // True as the jump begins.
    bool Step(std::uint64_t now, const GripSample& hands, const Pose& head, const std::optional<LadderSpot>& spot, bool refused) {
        if (last_ && (now < last_ || now - last_ > kGapMs)) Interrupt();
        last_ = now;
        if (spot) See(*spot, head.position);
        if (left_ || !Going(now)) jumped_ = 0;  // on a ladder again, or still
        left_ = false;
        if (jumped_) return false;
        const bool seen = !(hands.paused & 3u) && hands.grips[0] && hands.grips[1];
        if (!seen) {  // nothing is pulled out of sight, and the pull starts anew where the hands come back
            for (auto& hand : hands_) hand.lost = true;
            asked_ = 0;
        }
        for (std::size_t side = 0; side < hands_.size(); ++side) Follow(side, hands, head.position);
        if (!hands_[0].closed || !hands_[1].closed) {
            asked_ = 0;
            return false;
        }
        if (!seen) return false;
        for (auto& hand : hands_) {
            if (hand.down < kPull) hand.since = 0;
            else if (!hand.since) hand.since = now;
        }
        if (!asked_ && !spent_) {
            for (auto& hand : hands_)  // first, for the other one may come down in the very sample that is too late
                if (hand.since && now - hand.since > kTogetherMs) hand.high -= hand.down, hand.down = 0, hand.since = 0;
            if (last_bars_ && hands_[0].since && hands_[1].since) asked_ = now;
        }
        // Below the last bars a pull asks for nothing, but its time counts: two old ones, a second apart, are not one as he comes up there.
        if (!last_bars_) {
            asked_ = 0;
            return false;
        }
        if (!asked_ || spent_ || !refused || now - asked_ > kAnswerMs) return false;
        const auto way = Way(head);
        if (!way || way->ahead < kFacing) return false;
        spent_ = true;
        jumped_ = now;
        return true;
    }

    // Off the ladder. The hands have to open before they ask for the next one.
    void Leave() {
        left_ = jumped_ != 0;
        asked_ = 0;
        hands_ = {};
    }

    // The game has not answered yet. It does so only while the stick goes up, and a pull may end before that.
    bool Asks(std::uint64_t now) const { return asked_ && !spent_ && now - asked_ <= kAnswerMs; }
    bool Going(std::uint64_t now) const { return jumped_ && now >= jumped_ && now - jumped_ < kAirMs; }
    bool Presses(std::uint64_t now) const { return Going(now) && now - jumped_ < kPressMs; }
    // The stick that goes at the ladder, wherever he looks meanwhile.
    std::optional<Stick> Way(const Pose& head) const {
        const auto axes = FloorAxesOf(head);
        return axes && Length(toward_) > .5f ? std::optional(Stick{Dot(toward_, axes->right), Dot(toward_, axes->forward)}) : std::nullopt;
    }

private:
    static constexpr float kClose = .75f, kOpen = .4f;  // of the grip
    static constexpr std::uint64_t kGapMs = 250;
    struct Hand {
        bool ready = false, closed = false, lost = false;
        float high = 0, down = 0;  // along the ladder from the head, since both have been closed
        std::uint64_t since = 0;   // when it was down by a pull
    };

    void See(const LadderSpot& spot, Vec3 head) {
        last_bars_ = spot.body > spot.top - kUnder;
        up_ = spot.up;
        auto face = Cross(spot.up, spot.across);
        face.y = 0;
        const float length = Length(face);
        toward_ = length > .5f ? face * (1 / length) : Vec3{};  // one that lies flat has no rock before it
        if (Dot(spot.foot + spot.up * Dot(head - spot.foot, spot.up) - head, toward_) < 0) toward_ = toward_ * -1.f;
    }

    void Follow(std::size_t side, const GripSample& hands, Vec3 head) {
        auto& hand = hands_[side];
        if (hands.paused >> side & 1 || !hands.grips[side]) return;  // the cameras have lost it: a fist stays one
        const float grip = hands.curls[side].grip, at = Dot(hands.grips[side]->position - head, up_);
        if (!std::isfinite(at)) return;
        if (!(grip > kOpen)) {
            hand = {.ready = grip >= 0};
            spent_ = false;
            return;
        }
        if (!hand.closed) {
            if (!hand.ready || grip < kClose) return;
            hand.closed = true;
            hand.high = at;
        }
        // While the other one is open this hand climbs, and that is no part of it.
        hand.high = hands_[1 - side].closed && !hand.lost ? (std::max)(hand.high, at) : at;
        hand.lost = false;
        hand.down = hand.high - at;
    }

    std::array<Hand, 2> hands_{};
    Vec3 up_{0, 1, 0}, toward_{};
    bool last_bars_ = false, spent_ = false, left_ = false;
    std::uint64_t last_ = 0, asked_ = 0, jumped_ = 0;
};

}  // namespace core
