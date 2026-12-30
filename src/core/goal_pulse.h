// Pulse once on entering the direction of the order. This is a bearing, not a route around obstacles.
#pragma once

#include "core/goal_arrow.h"
#include "core/rumble.h"

namespace core {

class GoalPulse {
public:
    Tick Point(std::uint64_t now, std::uint64_t mission, const GoalArrow& direction) {
        if (!mission || !direction.shown || direction.here || !direction.step || *direction.step < 0 ||
            *direction.step >= GoalArrow::kSteps || !direction.metres) {
            *this = {};
            return {};
        }
        if (mission != mission_ || now < seen_ || now - seen_ > 150) *this = {};
        mission_ = mission;
        seen_ = now;
        const int steps = std::min(*direction.step, GoalArrow::kSteps - *direction.step);
        if (steps >= 4) latched_ = false;
        if (steps > 2 || latched_) {
            since_.reset();
            return {};
        }
        if (!since_) since_ = now;
        if (now - *since_ < 65) return {};
        latched_ = true;
        return {.30f, 32, 0, 0, 0, TickRank::Message};
    }

private:
    std::uint64_t mission_ = 0, seen_ = 0;
    std::optional<std::uint64_t> since_;
    bool latched_ = false;
};

}  // namespace core
