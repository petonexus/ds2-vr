// Walk with a low open hand or reach out once from rest. The game's current offer alone says what the button would do.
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
        if (!allowed || !head || !axes || now < last_) {
            *this = {};
            return false;
        }
        // A low hand can overlap the bottom of the balance gesture. Reserve two extended arms for the straps.
        const auto out = [&](std::size_t side) {
            return hands[side].grip && PlaceOf(*head, *axes, hands[side].grip->position, side).out >= .35f;
        };
        if (out(0) && out(1)) {
            *this = {};
            return false;
        }
        if (now - last_ > 100) stays_ = {}, reaches_ = {}, tapping_ = false;
        last_ = now;
        if (!offered) tapping_ = false;
        for (std::size_t side = 0; side < 2; ++side) {
            auto& stay = stays_[side];
            const auto& hand = hands[side];
            const bool open = hand.grip && hand.free && hand.curl.grip <= kOpenHand && hand.curl.index <= kOpenFinger;
            const auto at = open ? PlaceOf(*head, *axes, hand.grip->position, side) : FromEyes{};
            const bool low = open && at.out >= kOut && at.up <= kUp;
            bool reached = false;
            if (!walks && offered && open) reached = reaches_[side].Follow(now, at, hand.grip->position, axes->right * (side ? 1.f : -1.f));
            else reaches_[side] = {};
            if (low && (walks || reached)) {
                if (!stay || stay->walking != walks) stay = Stay{now, now, walks};
                stay->last = now;
            } else if (stay && (!walks || now - stay->last > kMissMs)) stay.reset();
            const bool held = stay && stay->last == now && now - stay->since >= kHoldMs;
            if (!held || !offered || took_ || (pressed_ && now - *pressed_ < kAgainMs)) continue;
            pressed_ = now;
            tapping_ = true;
            took_ = side;
        }
        if (took_) reaches_ = {};  // another stationary tap needs another reach, even if both hands went out
        return tapping_ && pressed_ && now - *pressed_ < kPressMs;
    }
    // The hand that began a press in this frame, for a tick in that hand alone.
    std::optional<std::size_t> took() const { return took_; }

private:
    // At rest require a sample on the way across the 10 cm band. A static pose or a tracking jump is not a reach.
    struct Reach {
        std::optional<std::uint64_t> start;
        Vec3 from{};
        bool crossed = false;

        bool Follow(std::uint64_t now, FromEyes at, Vec3 hand, Vec3 outward) {
            if (!(at.ahead >= -.10f)) *this = {};
            else if (at.out <= kOut - .10f || at.up >= kUp + .10f) *this = {now, hand, false};
            else if (at.out < kOut || at.up > kUp) crossed = true;
            // The hand itself must travel. A lean or turn moves the target around a resting controller.
            return start && crossed && now - *start <= 1000 && (Dot(hand - from, outward) >= .08f || from.y - hand.y >= .08f);
        }
    };
    struct Stay {
        std::uint64_t since, last;
        bool walking;
    };
    std::array<Reach, 2> reaches_{};
    std::array<std::optional<Stay>, 2> stays_{};
    std::uint64_t last_ = 0;
    bool tapping_ = false;
    std::optional<std::uint64_t> pressed_;
    std::optional<std::size_t> took_;
};

}  // namespace core
