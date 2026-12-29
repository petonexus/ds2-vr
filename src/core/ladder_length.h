// The length of a ladder, chosen with both hands while its preview is up. Two closed hands that move apart ask for the long one, and
// two that come together for the short one. The game has only these two and one button that swaps them, so the button is pressed
// only when the game shows the other one, and once.
//
//   - What the hands ask for changes with `kStep` metres of the distance between them, from where they closed at first and then from
//     the farthest that they got that way. So a hand that trembles, or one that goes on the same way, asks for nothing more.
//   - After a press the game's word on the length is waited for, for `kAnswerMs` at most. Until then nothing is pressed, whatever the
//     hands do. What they asked for last is compared with that word, so the length never goes past it.
//   - A press that the game does not follow is not repeated: a kit with one charge has no long ladder. The hands have to ask anew.
//   - The button on the controller may swap the length at any time. The hands do not take that back.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

class LadderLength {
public:
    struct Sample {
        std::uint64_t time;
        std::array<std::optional<Vec3>, 2> hands;  // in the room; a hand that is lost or does something else is none
        std::array<float, 2> grips;                // how far each is closed
        std::optional<bool> long_one;              // what the game shows now, while it says so
    };
    static constexpr float kCloses = .6f, kOpens = .4f, kStep = .15f;
    // The trial that saw the swap pressed for 180 ms and read the other length 350 ms later (tools/placement_trial.py).
    static constexpr std::uint64_t kPressMs = 150, kAgainMs = 300, kAnswerMs = 1000;

    void Cancel() { *this = {}; }

    // Once per frame while the preview is up. The answer is whether to hold the button down.
    bool Follow(const Sample& now) {
        Choose(now);
        if (press_) {
            const auto passed = now.time - press_->at;
            if (passed >= kAnswerMs || (passed >= kAgainMs && now.long_one == press_->for_long)) press_.reset();
        }
        if (!press_ && asks_ && now.long_one) {
            if (*now.long_one != *asks_) press_ = Press{now.time, *asks_};
            asks_.reset();
        }
        return press_ && now.time - press_->at < kPressMs;
    }

private:
    struct Press {
        std::uint64_t at;
        bool for_long;
    };

    void Choose(const Sample& now) {
        const float least = closed_ ? kOpens : kCloses;
        closed_ = now.hands[0] && now.hands[1] && now.grips[0] > least && now.grips[1] > least;
        if (!closed_) {
            from_.reset();
            apart_.reset();
            asks_.reset();
            return;
        }
        const float span = Length(*now.hands[1] - *now.hands[0]);
        if (!from_) from_ = span;
        if (apart_) from_ = *apart_ ? std::max(*from_, span) : std::min(*from_, span);
        const bool parts = span - *from_ >= kStep, joins = *from_ - span >= kStep;
        if (!parts && !joins) return;
        apart_ = parts;
        asks_ = parts;
        from_ = span;
    }

    bool closed_ = false;
    std::optional<float> from_;  // the distance that the next step is measured from
    std::optional<bool> apart_;  // the way of the last step
    std::optional<bool> asks_;   // what the hands want and the game's word has not been compared with yet
    std::optional<Press> press_;
};

}  // namespace core
