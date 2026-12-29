#include "core/steady_eye.h"

#include <algorithm>
#include <cmath>

namespace core {
namespace {

constexpr double kGroundSeconds = 0.2, kGroundOff = 0.2;  // how long a step takes, and how far the view may be off meanwhile
constexpr double kSeatOff = 0.08;                         // the same on a seat, where that moves the whole ride in the view
constexpr double kSlowSeconds = 0.35, kLevelSeconds = 0.15;
// Walking, carrying and climbing lower the head by up to 0.2 m. A crouch is farther than this from standing.
constexpr double kPosture = 0.25;
constexpr double kStill = 0.02, kSettleSeconds = 0.4;
constexpr double kMeasureSeconds = 0.75, kHighestStanding = 1.85;
constexpr double kJump = 1, kGap = 0.25;  // metres or seconds between two frames that are not one walk
constexpr double kHoldSeconds = 3;  // how long the view stays up after the head comes up, if the animation does not stand

double Share(double seconds, double constant) { return 1 - std::exp(-seconds / constant); }

double Rest(double level, double standing) { return std::abs(level - standing) < kPosture ? standing : level; }

}  // namespace

std::optional<bool> SteadyEye::crouched() const {
    if (!state_) return {};
    return std::min(state_->slow, state_->lowest.value_or(state_->slow)) < standing_.value_or(kStanding) - kPosture;
}

std::optional<double> SteadyEye::height_above_ground() const {
    if (!state_) return {};
    return state_->level + state_->lift;
}

double SteadyEye::below_standing() const {
    const auto standing = standing_.value_or(kStanding);
    return standing - height_above_ground().value_or(standing);
}

double SteadyEye::Follow(double ground, double eyes, double seconds, bool head_down, bool quiet, Motion motion, bool stays_low) {
    const bool seated = motion == Motion::Seat;
    const double height = eyes - ground;
    double standing = standing_.value_or(kStanding);
    if (!state_ || seated != (state_->motion == Motion::Seat) ||
        !(seconds >= 0 && seconds < kGap) || std::abs(ground - state_->first) > kJump) {
        const double level = seated ? height : Rest(height, standing);
        state_ = State{ground, ground, height, level, level};
        state_->motion = motion;
        // The first quiet standing measurement takes a few frames to reach the
        // eyes. A tracking gap during that blend must not finish it in one step.
        // Carry only the height above this ground, never an old world position.
        if (settling_ && !seated && !head_down && level == standing) {
            state_->level = *settling_;
            return ground + state_->level;
        }
        settling_.reset();
        if (head_down && !seated) {
            state_->hold = kHoldSeconds;
            state_->lift = standing - level;
        }
        return ground + level + state_->lift;
    }
    auto& s = *state_;
    const double shown = s.level + s.lift;
    // Drop the flight from the ground filters, including the first contact on the way down.
    if (motion == Motion::Jump || s.motion == Motion::Jump) s.first = s.second = ground;
    s.motion = motion;
    if (motion == Motion::Jump) {
        s.quiet = 0;
        return ground + shown;
    }  // the level of the view in the last frame
    // Twice the first filter less the second has no delay on a steady slope.
    const double share = Share(seconds, kGroundSeconds);
    s.first += share * (ground - s.first);
    s.second += share * (s.first - s.second);
    const double off = seated || motion == Motion::Saddle ? kSeatOff : kGroundOff;
    const double smooth = std::clamp(2 * s.first - s.second, ground - off, ground + off);

    s.slow += Share(seconds, kSlowSeconds) * (height - s.slow);
    if (seated) {
        // Keep chassis smoothing and room-scale compensation without snapping the cab up to standing.
        s.level += Share(seconds, kLevelSeconds) * (height - s.level);
        return smooth + s.level;
    }
    if (!standing_) {
        const bool idle = quiet && height >= kStanding - kStill && height <= kHighestStanding &&
                          std::abs(height - s.slow) < kStill;
        s.quiet = idle ? s.quiet + seconds : 0;
        if (s.quiet >= kMeasureSeconds) {
            standing = std::clamp(s.slow, kStanding, kHighestStanding);
            standing_ = standing;
            if (s.held == kStanding) {
                s.held = standing;
                settling_ = s.level;
            }
        }
    }
    if (stays_low) s.held = s.lowest = std::min(s.lowest.value_or(s.slow), s.slow);
    else if (s.lowest || (s.held && std::abs(s.slow - *s.held) > kPosture)) {
        s.lowest.reset();
        s.held.reset();
        s.settled = 0;
    }
    // A tall standing animation reaches 1.82 m. Stop on the way past standing instead of following it up
    // those last ten centimetres and then coming back down once it settles.
    if (!s.held && s.level < standing && s.slow >= kStanding && Rest(s.slow, standing) == standing) s.held = standing;
    if (!s.held) {
        s.settled = std::abs(s.slow - s.level) < kStill ? s.settled + seconds : 0;
        if (s.settled >= kSettleSeconds) s.held = Rest(s.level, standing);
    }
    const double pace = Share(seconds, kLevelSeconds);
    s.level += pace * (s.held.value_or(s.slow) - s.level);
    if (settling_) {
        if (!head_down && !s.hold && s.held == standing && standing - s.level > .0005) settling_ = s.level;
        else settling_.reset();
    }

    // The view goes up to standing at the pace of its level and stays there. It is let go when the level of the animation has
    // come back to standing, or when the time is up, and then it goes to that level at the same pace.
    if (head_down) s.hold = kHoldSeconds;
    else if (s.level > standing - kStill) s.hold = 0;
    else s.hold = std::max(0.0, s.hold - seconds);
    s.lift = s.hold > 0 ? shown + pace * (standing - shown) - s.level : s.lift * (1 - pace);
    return smooth + s.level + s.lift;
}

}  // namespace core
