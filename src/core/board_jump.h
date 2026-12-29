// On the board, knees a little bent and then up with both arms: a jump, on the button that the click of the right stick has.
//
// He asked for it on 25 December 2026 and showed it twice (S009, 4:01 and 4:07 of the video): the head came up by 12 and by
// 15 cm and both hands from 75 cm under the eyes to in front of the face, within half a second, one of them on the trigger that drives.
// In 42 minutes of all his rides (15 sessions) these limits hear those two and nothing else. Without the knees they hear four more.
// In the two sessions after it (S008 and S010) they hear twelve, each one him coming up out of a crouch with both
// arms from the belt to over the eyes: his head rose by 24 to 46 cm, and the trigger was down. With
// the switch on, the board jumped for him at 40:38 of the first, without a click of the stick. In the second the jump was out of the build.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

class BoardJump {
public:
    static constexpr float kBelt = -.50f, kFace = -.30f, kKnees = .06f;  // metres: the hands from the eyes, and the way of the head up
    static constexpr std::uint64_t kRiseMs = 600, kPulseMs = 150;

    // Once per frame, with the head and the hands as the room has them. True while the button is to be held.
    bool Follow(std::uint64_t now, const std::optional<Vec3>& head, const std::array<std::optional<Vec3>, 2>& hands, bool allowed) {
        if (!allowed || now < last_) *this = {};
        last_ = now;
        if (!allowed || !head) return jumped_ && now - *jumped_ < kPulseMs;
        auto& bucket = heads_[now / kStepMs % heads_.size()];
        if (bucket.step != now / kStepMs) bucket = {now / kStepMs, head->y};
        bucket.low = (std::min)(bucket.low, head->y);
        bool up = true;
        for (std::size_t side = 0; side < hands.size(); ++side) {
            const auto height = hands[side] ? std::optional(hands[side]->y - head->y) : std::nullopt;
            if (height && *height <= kBelt) low_[side] = now;
            up = up && height && *height >= kFace && low_[side] && now - *low_[side] <= kRiseMs;
        }
        if (up) {
            float lowest = head->y;
            for (const auto& past : heads_) if (past.step && now / kStepMs - past.step <= kRiseMs / kStepMs) lowest = (std::min)(lowest, past.low);
            if (head->y - lowest >= kKnees) jumped_ = now, low_ = {};
        }
        return jumped_ && now - *jumped_ < kPulseMs;
    }

private:
    static constexpr std::uint64_t kStepMs = 50;
    struct Low {
        std::uint64_t step = 0;
        float low = 0;
    };
    std::array<Low, kRiseMs / kStepMs + 1> heads_{};       // how low the head was in each twentieth of a second
    std::array<std::optional<std::uint64_t>, 2> low_{};    // when each hand was last at the belt
    std::optional<std::uint64_t> jumped_;
    std::uint64_t last_ = 0;
};

}  // namespace core
