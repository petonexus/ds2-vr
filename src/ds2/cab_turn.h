// The view comes to the truck's front at once and in the dark, and does not turn by itself before the player's eyes.
#pragma once

#include <algorithm>
#include <atomic>

#include "core/screen.h"

namespace ds2 {

class CabTurn {
public:
    static constexpr double kHalf = core::Fade::kHalfMs / 1000.;  // seconds to dark, and as long back to light
    static constexpr double kOnItsWay = .2;  // until the headset has the first picture that a slow game drew after the turn
    static constexpr double kLongest = 1;    // the light comes back although the camera never took the turn

    // On the camera's thread, once a frame. True in the one frame that takes the whole turn: nobody sees anything by then.
    bool Take(bool wanted, double now) {
        const bool waits = began_ >= 0 && turned_ < began_;
        if (!waits) {
            if (wanted) began_ = now - (1 - Light(now)) * kHalf;  // from the light there is
            return false;
        }
        if (wanted && now - began_ < kHalf + .02) return false;
        turned_ = now;
        return wanted;
    }

    // Any thread, from 0 to 1.
    float Light(double now) const {
        const double began = began_, turned = turned_;
        if (began < 0 || now < began) return 1;
        const double back = turned < began ? began + kLongest : turned + kOnItsWay;
        return static_cast<float>(std::clamp(std::max(1 - (now - began) / kHalf, (now - back) / kHalf), 0., 1.));
    }

private:
    std::atomic<double> began_ = -1, turned_ = -1;
};

}  // namespace ds2
