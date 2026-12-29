// Both open hands held before the eyes, as round a pair of binoculars, and moved forward twice: he looks far (#154).
//
// He showed it himself on 25 December 2026 (S014, 48:03 of the voice): both hands open, 18 cm apart and 3 cm under the eyes,
// from 13 to 43 cm ahead, back, and out again, in one second. Over 163 minutes on foot with empty hands (15 sessions) these limits hear
// that five times, all within the 23 seconds in which he tried it, and nothing else. Much wider ones hear the same five.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

class EyePushes {
public:
    struct Hand {
        std::optional<Pose> grip;  // in the same space as the head
        bool open = false;         // neither its grip nor its trigger is pressed
    };
    static constexpr float kNear = .24f, kFar = .28f, kWay = .10f, kBack = .06f;  // metres ahead of the eyes, out and back
    static constexpr float kApart = .14f;                                         // one hand ahead of the other
    static constexpr float kOut = .26f, kUnder = .25f, kOver = .12f;              // from the eyes: to its own side, below, above
    static constexpr std::uint64_t kPushMs = 600, kBothMs = 2000, kMissMs = 60;

    // Once per frame. True in the frame that ends the second push.
    bool Follow(const std::optional<Pose>& head, const std::array<Hand, 2>& hands, bool allowed, std::uint64_t now) {
        const auto ahead = allowed && head ? Ahead(*head, hands) : std::nullopt;
        if (!ahead) {
            if (!allowed || now < seen_ || now - seen_ > kMissMs) *this = {};
            return false;
        }
        if (seen_ && now - seen_ > kMissMs) *this = {};
        seen_ = now;
        if (count_ && now - first_ > kBothMs) count_ = 0;
        if (step_ == Step::Comes) {
            if (*ahead <= kNear) step_ = Step::Near, turn_ = *ahead, left_ = now;
        } else if (step_ == Step::Near) {
            if (*ahead <= turn_ + .02f) left_ = now;
            turn_ = (std::min)(turn_, *ahead);
            if (*ahead < (std::max)(turn_ + kWay, kFar)) return false;
            step_ = Step::Out, turn_ = *ahead;
            if (now - left_ > kPushMs) count_ = 0;
            else if (count_++ == 0) first_ = now;
            else {
                count_ = 0;
                return true;
            }
        } else {
            turn_ = (std::max)(turn_, *ahead);
            if (*ahead <= turn_ - kBack) step_ = Step::Near, turn_ = *ahead, left_ = now;
        }
        return false;
    }

private:
    // How far ahead of the eyes both hands are, in the middle; none unless both are open and before them.
    static std::optional<float> Ahead(const Pose& head, const std::array<Hand, 2>& hands) {
        std::array<float, 2> ahead{};
        for (std::size_t side = 0; side < 2; ++side) {
            if (!hands[side].grip || !hands[side].open) return {};
            const auto at = Rotate(Conjugate(head.orientation), hands[side].grip->position - head.position);
            const float out = side ? at.x : -at.x;
            if (!(out >= -.02f && out <= kOut && at.y >= -kUnder && at.y <= kOver)) return {};
            ahead[side] = -at.z;
        }
        if (!(std::abs(ahead[0] - ahead[1]) <= kApart)) return {};
        return (ahead[0] + ahead[1]) / 2;
    }
    enum class Step { Comes, Near, Out } step_ = Step::Comes;
    int count_ = 0;
    float turn_ = 0;  // the nearest since they came back, or the farthest since they went out
    std::uint64_t seen_ = 0, left_ = 0, first_ = 0;
};

}  // namespace core
