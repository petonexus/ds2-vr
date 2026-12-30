// Optional second-hand preparation for an immersive throw. This gesture owns no inventory or timer.
#pragma once

#include <cstdint>
#include <optional>

#include "core/pose.h"

namespace core {

class GrenadePin {
public:
    struct Hand { Vec3 position; float grip; };
    bool pulled() const { return pulled_; }
    bool holding() const { return start_.has_value(); }

    // The right hand stays on the grenade. Close the left hand in a shell around it, then pull outwards.
    // Both hands are in the same tracking space. A headset turn does not change the direction of the pull.
    bool Follow(std::uint64_t now, Vec3 right, Hand left) {
        constexpr float kNear = .17f, kFar = .30f;
        const auto between = left.position - right;
        const float apart = Length(between);
        if (left.grip <= .4f) {
            start_.reset();
            open_ = apart >= kNear && apart <= kFar;
        }
        if (pulled_) return false;
        if (!start_) {
            if (!(apart >= kNear && apart <= kFar)) open_ = false;
            if (open_ && left.grip >= .6f) {
                start_ = Grab{now, right, left.position, between * (1.f / apart), apart};
                open_ = false;
            }
            return false;
        }
        const auto& from = *start_;
        const auto elapsed = now - from.at;
        const auto travel = left.position - from.left;
        if (elapsed > 650 || !(apart >= kNear && Length(right - from.right) <= .06f && Length(travel) <= .35f)) {
            start_.reset();
            return false;
        }
        if (elapsed < 40 || Dot(travel, from.out) < .10f || apart - from.apart < .08f) return false;
        pulled_ = true;
        return true;
    }

private:
    struct Grab { std::uint64_t at; Vec3 right, left, out; float apart; };
    std::optional<Grab> start_;
    bool open_ = false, pulled_ = false;
};

}  // namespace core
