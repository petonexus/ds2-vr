// Optional, short angular damping of the posed long gun. No position, trigger or gesture input.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>

#include "core/pose.h"

namespace core {

class AimWeight {
public:
    void Reset() { last_.reset(); }

    Quat Follow(Quat aim, std::uint64_t now, bool supported, std::optional<std::uint64_t> input = {}, float strength = 1) {
        const float norm = aim.x * aim.x + aim.y * aim.y + aim.z * aim.z + aim.w * aim.w;
        if (!(std::abs(norm - 1) < .003f)) {
            Reset();
            return aim;
        }
        // Never drag an old aim through a tracking break, a support change or a slow frame.
        constexpr std::uint64_t kGapMs = 80;
        // Two model poses can share a clock tick while a new controller sample arrives between them.
        // Conversely, repeated poses of the same sample must not hide a long break in controller input.
        const auto sample = input.value_or(now);
        if (last_ && (sample < sample_ || sample - sample_ >= kGapMs || (sample != sample_ && now == *last_))) Reset();
        sample_ = sample;
        if (last_ && supported_ == supported && now >= *last_ && now - *last_ < kGapMs) {
            if (now == *last_) return pointed_;
            const float ms = static_cast<float>(now - *last_);
            const auto turn = Multiply(Conjugate(pointed_), aim);
            // The vector part measures sin(half the turn) even when two nearby rotations round
            // to a dot product of one. Quaternion sign changes leave its length unchanged.
            const float sine = Length({turn.x, turn.y, turn.z});
            constexpr float half_degree = std::numbers::pi_v<float> / 360.f;
            const float direct = std::min(.75f, .060f * ms) * half_degree;
            const float soft = std::min(.22f * half_degree, .45f * direct);
            if (sine < direct) {
                const auto raw = aim;
                constexpr float kTimeMs = 27.f;
                // Fade the remaining angle from the soft limit to zero. Fading only the fraction
                // of an ever larger turn can make the next frame overshoot the cutoff, then repeat.
                const float weight = sine <= soft ? 1.f : (soft / sine) * ((direct - sine) / (direct - soft));
                aim = Between(aim, pointed_, weight * std::exp(-ms / kTimeMs));
                // Apply the shoulder blend to the final pose, independently of the small-turn response.
                if (strength < 1) aim = Between(raw, aim, std::max(0.f, strength));
            }
        }
        last_ = now;
        supported_ = supported;
        return pointed_ = aim;
    }

private:
    std::optional<std::uint64_t> last_;
    std::uint64_t sample_ = 0;
    Quat pointed_;
    bool supported_ = false;
};

}  // namespace core
