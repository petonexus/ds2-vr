// Holds a thing that hangs beside the left shoulder there, whichever way the arm under it swings. From the shoulder, along the
// drawn trunk: right, ahead, up, in metres.
#pragma once

#include <algorithm>
#include <cmath>

#include "core/pose.h"

namespace core {

class ShoulderHold {
public:
    // Where the sensor may be. In a scan it stands 16 cm outside the shoulder and 20 to 30 behind it. Its open leaves reach some
    // 30 cm around it, so no farther in and no farther ahead than this do they stay out of a look straight on.
    static constexpr Vec3 kLeast{-.50f, -.55f, -.35f}, kMost{-.10f, -.08f, .45f};
    // Raised over the shoulder it comes ahead, for a glance to the left to show its head, which hangs some 10 cm ahead of the end
    // of the arm. On 2026-12-22 the player had to turn 45 degrees for it. This takes 24, and leaves it out of a look straight on.
    // Not lower than this: there the straps, the arm and the cargo are.
    static constexpr float kAhead = .05f, kPull = .20f;    // as far as this, and by no more than that
    static constexpr float kLow = .05f, kRaised = .20f;    // from none of it to all of it
    static constexpr float kComesS = .05f, kGoesS = .30f;  // how fast the hold takes a swing back, and how gently it lets go
    static constexpr float kFar = 2.5f;                    // farther than this it is not on this back at all

    // Where a thing is held that would be here.
    static Vec3 Held(Vec3 at) {
        const float raised = std::clamp((at.z - kLow) / (kRaised - kLow), 0.f, 1.f);
        const float most = std::lerp(kMost.y, kAhead, raised);
        const float ahead = std::min(std::clamp(at.y, kLeast.y, most) + kPull * raised, most);
        return {std::clamp(at.x, kLeast.x, kMost.x), ahead, std::clamp(at.z, kLeast.z, kMost.z)};
    }
    // `at`: where the thing would be without the shift. Gives the shift for this update.
    Vec3 Hold(Vec3 at, float seconds) {
        if (!(Length(at) <= kFar) || !(seconds >= 0)) return shift_ = {};
        const auto need = Held(at) - at;
        const float time = Length(need) > Length(shift_) ? kComesS : kGoesS;
        const auto part = [seconds](float by) { return 1 - std::exp(-seconds / by); };
        // What it was brought ahead is taken back at once, or a swing to the front would carry it there on top.
        const auto rest = need - shift_;
        const float ahead = rest.y * part(rest.y < 0 ? kComesS : time);
        return shift_ = shift_ + Vec3{rest.x * part(time), ahead, rest.z * part(time)};
    }
    Vec3 shift() const { return shift_; }
    void Drop() { shift_ = {}; }

private:
    Vec3 shift_{};
};

}  // namespace core
