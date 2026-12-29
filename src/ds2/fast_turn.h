// More picture at both sides while the head turns fast. A generator shows a picture some seven pulses after its head was asked for,
// and the camera looks ahead by as much (xr/head_lead.h). A head that starts, stops or turns back within that time can still end up
// beside the picture by its speed times the lead. Nobody sees sharpness in such a turn, so the field pays for it there and only there.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "ds2/eyes.h"

namespace ds2 {

class FastTurn {
public:
    static constexpr float kMost = .1745f;  // 10 degrees, from 128 degrees/s
    // `drawn` is the lens with its ordinary margin over `base`. The result is as wide or wider, with the same centre.
    EyeLens Open(const EyeLens& base, const EyeLens& drawn, core::Quat look, std::int64_t time, bool on, float most = kMost) {
        const auto before = last_;
        last_ = {on ? time : 0, look};
        const float passed = static_cast<float>(time - before.time) * 1e-9f;
        if (!on || !before.time || !(passed > 0 && passed < .1f)) {
            if (!on) more_ = hold_ = 0;
            return Wider(base, drawn);
        }
        // About the head's own upright axis: that is what moves the picture sideways, with the head tilted too.
        const auto step = core::Multiply(core::Conjugate(before.look), look);
        const float angle = 2 * std::abs(std::atan2(step.y, std::abs(step.w)));
        const float wanted = angle < .6f ? std::min(most, angle / passed * kLate) : 0;
        const float goal = wanted > kOrdinary ? wanted : 0;
        if (goal >= more_ && goal > 0) hold_ = kHold;
        else hold_ = std::max(0.f, hold_ - passed);
        if (goal > more_) more_ = std::min(goal, std::max(more_, kOrdinary) + kIn * passed);
        else if (!hold_) more_ = std::max(goal, more_ - kOut * passed);
        return Wider(base, drawn);
    }

private:
    static constexpr float kLate = .078f;        // seconds: the lead
    static constexpr float kOrdinary = .061f;    // 3.5 degrees: up to 45 degrees/s TurnLens has it covered
    // Radians/s. In: 2.5 degrees with each pair of 30 a second, so that no two pairs differ much in scale. Out: gone in .4 s.
    static constexpr float kIn = 1.3f, kOut = .4f, kHold = .1f;

    EyeLens Wider(const EyeLens& base, EyeLens drawn) const {
        if (!(more_ > 0)) return drawn;
        float outer = 0;
        for (const auto& f : base.fields) outer = std::max({outer, -f.left, f.right});
        const auto& own = base.fields[0];
        const float gain = std::tan(std::min(1.2f, std::atan(outer) + more_)) / outer;
        const float has = (drawn.fields[0].right - drawn.fields[0].left) / (own.right - own.left);
        if (!(outer > .1f && gain > has && has > 0)) return drawn;
        // The same factor on both sides of both eyes, as TurnLens does it: the middle stays between the same pixels.
        for (auto& f : drawn.fields) f.left *= gain / has, f.right *= gain / has;
        return drawn;
    }

    struct {
        std::int64_t time = 0;
        core::Quat look{};
    } last_;
    float more_ = 0, hold_ = 0;  // radians past the edge of `base`, and seconds that it stays
};

}  // namespace ds2
