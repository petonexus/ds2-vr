// Carries a run of the arms over a jump (core/arm_jump.h). In his 14 jumps out of a run (session S024) no stroke came for
// 1.8 to 2.6 s: the arms wind up behind the hips, fly up, come down and swing again. The run ended a quarter of a second before the
// throw, and the player jumped out of a walk.
//
//   - Winding up: after the last stroke both hands come by the belt and keep moving. A hand that only stops rests within a quarter of
//     a second. Of his 34 runs that really ended 23 end at the same moment as without this, and 8 up to 0.6 s later.
//   - Only a run that is still up as the arms fly goes on in the air, and after that until they swing again or a hand rests.
//   - A hand out of sight tells nothing, so its rest is not counted on.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

#include "core/pose.h"

namespace core {

class RunCarry {
public:
    static constexpr std::uint64_t kWindMs = 600, kLowMs = 350, kRestMs = 250, kAfterMs = 1600;

    // Once per frame, with the head and the hands as the room has them. `arms` is whether they run now, `air` whether they are up for a
    // jump, and `free` whether the hands are free for one and the stick says where to. True while the run is to go on.
    bool Follow(std::uint64_t now, const std::optional<Vec3>& head, const std::array<std::optional<Vec3>, 2>& hands, bool arms, bool air,
                bool free) {
        if (!free || now < last_) *this = {};
        const auto passed = now - std::exchange(last_, now);
        if (!free) return false;
        bool rests = false;
        for (std::size_t side = 0; side < 2; ++side) {
            auto& moved = moved_[side];
            if (head && hands[side]) {
                const auto at = *hands[side] - *head;
                if (!moved || Length(at - at_[side]) > kRest) at_[side] = at, moved = now;
                if (at.y < kBelt) low_[side] = now;
            } else if (moved) *moved += passed;
            rests = rests || (moved && now - *moved >= kRestMs);
        }
        if (arms) {
            ran_ = now;
            flew_.reset();
        }
        if (air && on_) flew_ = now;
        const auto low = [&](const auto& at) { return at && now - *at <= kLowMs; };
        on_ = arms || (flew_ ? now == *flew_ || (now - *flew_ <= kAfterMs && !rests)
                             : on_ && now - ran_ <= kWindMs && !rests && low(low_[0]) && low(low_[1]));
        if (!on_) flew_.reset();  // hands that move again after a rest begin nothing
        return on_;
    }
    bool on() const { return on_; }

private:
    static constexpr float kBelt = -.50f, kRest = .03f;  // metres, as for the jump and for the end of the run
    std::array<Vec3, 2> at_{};  // from the head, where each hand last moved to
    std::array<std::optional<std::uint64_t>, 2> low_{}, moved_{};
    std::optional<std::uint64_t> flew_;
    std::uint64_t last_ = 0, ran_ = 0;
    bool on_ = false;
};

}  // namespace core
