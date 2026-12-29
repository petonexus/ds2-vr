#include "xr/vibrator.h"

#include <algorithm>
#include <cmath>

namespace xr {

void Vibrator::Give(TouchInput& touch, const ControllerFrame& frame, const core::Motors& motors, std::uint64_t now,
                    const PerHand<core::Tick>& ticks) {
    using Kind = core::HandHaptics::Step::Kind;
    now_ = now;
    for (const Hand hand : kHands) {
        const bool held = frame.focused && frame.input[hand].active && frame.pose[hand].grip.valid;
        if (!held) {
            if (hands_[hand].Silence(now)) touch.StopPulse(hand);
            continue;
        }
        const float amplitude = core::Felt(hand == Hand::Left ? motors.left : motors.right);
        const auto step = hands_[hand].Next(now, amplitude, ticks[hand]);
        // After the felt curve, so that half the strength feels half as strong, the game's vibration and the ticks alike.
        if (step.kind == Kind::Pulse) {
            touch.Pulse(hand, std::min(1.0f, step.amplitude * strength_), static_cast<XrDuration>(step.ms) * 1'000'000);
        }
        if (step.kind == Kind::Stop) touch.StopPulse(hand);
    }
}

void Vibrator::SetStrength(float strength) {
    strength_ = std::isfinite(strength) ? std::clamp(strength, 0.1f, 1.5f) : 1.0f;
}

void Vibrator::Stop(TouchInput& touch) {
    for (const Hand hand : kHands) {
        if (hands_[hand].Silence(now_)) touch.StopPulse(hand);
    }
}

}  // namespace xr
