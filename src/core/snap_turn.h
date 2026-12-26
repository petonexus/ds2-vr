// Snap turning: one fixed turn for each push of the stick, never a smooth one. Decides how many degrees to add to the
// player's heading; where that heading is applied is for the caller.
//
//   - One snap per push: it fires when |x| reaches `engage` while armed, and arms again only when |x| falls to
//     `release`, so a stick resting between the two never repeats.
//   - Turning is only for the moments the player may turn (`allowed`). Any other moment disarms, and arming takes a
//     released stick seen while allowed, so a stick pushed during a menu or a cutscene cannot snap on the way out.
//   - A stick that is not a number counts as centred.
//   - The accumulated turn wraps into (-180, 180] and survives the moments that are not allowed.
#pragma once

#include <cmath>

namespace core {

struct SnapTurnConfig {
    bool enabled = true;
    int degrees = 45;      // each snap, kept between kSnapTurnMinDegrees and kSnapTurnMaxDegrees
    float engage = 0.5f;   // |stick x| that fires a snap
    float release = 0.3f;  // |stick x| that arms the next one
};

struct SnapTurnState {
    bool armed = true;
    int accumulated_degrees = 0;  // (-180, 180]
};

struct SnapTurnStep {
    int applied_degrees = 0;  // this update: 0, +degrees or -degrees
    int total_degrees = 0;    // the accumulated turn after this update
    bool fired = false;
};

inline constexpr int kSnapTurnMinDegrees = 15;
inline constexpr int kSnapTurnMaxDegrees = 90;

inline int ClampSnapTurnDegrees(int degrees) {
    if (degrees < kSnapTurnMinDegrees) return kSnapTurnMinDegrees;
    if (degrees > kSnapTurnMaxDegrees) return kSnapTurnMaxDegrees;
    return degrees;
}

inline int WrapSnapTurnDegrees(int degrees) {
    int wrapped = degrees % 360;
    if (wrapped <= -180) wrapped += 360;
    if (wrapped > 180) wrapped -= 360;
    return wrapped;
}

// 0 < release < engage <= 1.
inline bool SnapTurnThresholdsValid(const SnapTurnConfig& config) {
    return config.release > 0.0f && config.release < config.engage && config.engage <= 1.0f;
}

// `stick_x` is the turn axis, right positive. Positive degrees turn the view to the right; the caller maps that onto
// its own heading once.
inline SnapTurnStep UpdateSnapTurn(SnapTurnState& state, const SnapTurnConfig& config, float stick_x, bool allowed) {
    SnapTurnStep step;
    step.total_degrees = state.accumulated_degrees;
    const float x = std::isfinite(stick_x) ? stick_x : 0.0f;
    const float magnitude = std::fabs(x);
    if (!config.enabled || !SnapTurnThresholdsValid(config)) {
        state.armed = magnitude <= config.release;
        return step;
    }
    if (!allowed) {
        state.armed = false;
        return step;
    }
    if (!state.armed) {
        if (magnitude <= config.release) state.armed = true;
        return step;
    }
    if (magnitude >= config.engage) {
        const int degrees = ClampSnapTurnDegrees(config.degrees);
        step.applied_degrees = x > 0.0f ? degrees : -degrees;
        state.accumulated_degrees = WrapSnapTurnDegrees(state.accumulated_degrees + step.applied_degrees);
        state.armed = false;
        step.fired = true;
    }
    step.total_degrees = state.accumulated_degrees;
    return step;
}

}  // namespace core
