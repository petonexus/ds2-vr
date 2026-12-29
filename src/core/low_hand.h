// An open hand held low and away from the body while the player walks collects what the game offers to collect there, in place of
// its button. The hand never decides that something is there: without the game's offer of that very moment it presses nothing.
//
// Arms that swing in a walk stay nearer. He walked for 22 minutes with empty hands, and never held one open for 0.3 s, 55 cm under
// the eyes and 40 cm out. At 30 cm out he did ten times.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/hand_signs.h"

namespace core {

class LowHand {
public:
    static constexpr float kOut = .40f, kUp = -.55f;             // metres from the eyes: to the hand's own side, and below them
    static constexpr float kOpenHand = .35f, kOpenFinger = .3f;  // of a curl
    static constexpr std::uint64_t kHoldMs = 300, kMissMs = 50;  // so long, and a frame or two may miss
    // The game takes a tap as the button comes up, within 0.22 s. The next press gives it time to take the offer back.
    static constexpr std::uint64_t kPressMs = 120, kAgainMs = 500;

    // Once per frame. `walks`: the left stick is pushed. `offered`: a press of the button would collect now, and could do nothing
    // else. True while the button is to be held.
    bool Follow(std::uint64_t now, const std::optional<Pose>& head, const std::optional<FloorAxes>& axes, const SignHands& hands,
                bool walks, bool offered, bool allowed) {
        took_.reset();
        if (!allowed || !head || !axes || (pressed_ && now < *pressed_)) {
            *this = {};
            return false;
        }
        for (std::size_t side = 0; side < 2; ++side) {
            auto& stay = stays_[side];
            if (walks && Low(*head, *axes, hands[side], side)) {
                if (!stay || now < stay->last) stay = Stay{now, now};
                stay->last = now;
            } else if (stay && (now < stay->last || now - stay->last > kMissMs)) stay.reset();
            const bool held = stay && stay->last == now && now - stay->since >= kHoldMs;
            if (!held || !offered || took_ || (pressed_ && now - *pressed_ < kAgainMs)) continue;
            pressed_ = now;
            took_ = side;
        }
        return pressed_ && now - *pressed_ < kPressMs;
    }
    // The hand that began a press in this frame, for a tick in that hand alone.
    std::optional<std::size_t> took() const { return took_; }

private:
    static bool Low(const Pose& head, const FloorAxes& axes, const SignHand& hand, std::size_t side) {
        if (!hand.grip || !hand.free || !(hand.curl.grip <= kOpenHand) || !(hand.curl.index <= kOpenFinger)) return false;
        const auto at = PlaceOf(head, axes, hand.grip->position, side);
        return at.out >= kOut && at.up <= kUp;
    }
    struct Stay {
        std::uint64_t since, last;
    };
    std::array<std::optional<Stay>, 2> stays_{};
    std::optional<std::uint64_t> pressed_;
    std::optional<std::size_t> took_;
};

}  // namespace core
