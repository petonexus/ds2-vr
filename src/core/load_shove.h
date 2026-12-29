// A short shove from below settles the load on his back (issue 158): with the cargo list open, the open right hand rests under the
// pack for 0.3 s and then goes up by 10 cm in about a third of a second, still behind him.
//
// In 131.6 minutes of his own play on foot this happened once unasked with the list left out of it, and never with it, which is how
// the mod asks, in 270 minutes.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/cargo_list.h"
#include "core/hand_signs.h"
#include "core/head_moves.h"
#include "core/pose.h"

namespace core {

class LoadShove {
public:
    static constexpr std::uint64_t kRestMs = 300, kGapMs = 250;
    static constexpr float kStill = .04f;            // metres up or down that are still a rest
    static constexpr float kRise = .10f;             // and this far over the rest is a shove
    static constexpr std::uint64_t kRiseMs = 220;    // from the end of the rest to there: 10 cm in 0.35 s all in all
    static constexpr float kJump = 2;                // metres a second: a controller that the cameras found again, and no arm

    // Once per frame, on the clock of the headset's frames. True once for each shove. `open` is that the list is.
    bool Follow(std::uint64_t now, const std::optional<Pose>& head, const ListHand& hand, bool open) {
        const auto before = last_;
        const bool seen = std::exchange(tracked_, hand.tracked) == hand.tracked;
        last_ = now;
        const auto axes = head ? FloorAxesOf(*head) : std::nullopt;
        if (!open || !axes || !hand.at || !seen || now < before || now - before > kGapMs || hand.grip > CargoListHand::kOpen ||
            hand.index > CargoListHand::kOpen) return Forget();
        const auto place = PlaceOf(*head, *axes, *hand.at, 1);
        if (place.ahead > -CargoListHand::kFront) return Forget();
        // Both from the room's floor and from his eyes, so that a crouch and getting up move neither the load nor this.
        const Spot at{hand.at->y, place.up};
        if (rest_ && Far(at, spot_) > kJump * static_cast<float>(now - before) / 1000 + .005f) return Forget();
        spot_ = at;
        if (!rest_) return Rest(now, at, place);
        const float up = std::min(at.room - rest_->at.room, at.eyes - rest_->at.eyes);
        if (up <= kStill) {
            if (Far(at, rest_->at) > kStill) return Rest(now, at, place);
            rest_->until = now;
            return false;
        }
        if (rest_->until - rest_->since < kRestMs || now - rest_->until > kRiseMs) return Rest(now, at, place);
        if (up < kRise) return false;
        return !Forget();
    }

private:
    struct Spot {
        float room = 0, eyes = 0;  // the height of the hand over the room's zero, and from his eyes
    };
    struct Resting {
        Spot at;
        std::uint64_t since = 0, until = 0;
    };
    static float Far(Spot a, Spot b) { return std::max(std::abs(a.room - b.room), std::abs(a.eyes - b.eyes)); }
    bool Forget() {
        rest_.reset();
        return false;
    }
    // Only under the pack a rest counts.
    bool Rest(std::uint64_t now, Spot at, const FromEyes& place) {
        rest_.reset();
        if (CargoListHand::LowBehind(place)) rest_ = Resting{at, now, now};
        return false;
    }

    std::uint64_t last_ = 0;
    std::optional<Resting> rest_;
    Spot spot_{};
    bool tracked_ = false;
};

}  // namespace core
