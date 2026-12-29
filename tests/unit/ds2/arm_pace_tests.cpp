// The pace of the arm run as the VR menu sets it.
#include "ds2/arm_pace.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/fit.h"
#include "decima/run_rate.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "arm pace: %s\n", why);
    std::exit(1);
}

constexpr float kFrame = 1.f / 60;

float After(float now, bool raised, float percent, float seconds) {
    for (int i = 0; i < static_cast<int>(std::lround(seconds / kFrame)); ++i) {
        const float before = now;
        now = ds2::PaceNow(now, raised, percent, kFrame);
        Check(std::abs(now - before) < .01f, "a pace never jumps");
    }
    return now;
}

}  // namespace

int main() {
    using core::FitKey;
    const core::Fit fit;
    constexpr auto key = FitKey::RunPace;
    Check(std::abs(After(1, true, fit.Get(key), 2) - 1.2f) < 1e-4f, "the run with the arms starts 20 % faster");
    for (float percent = 0; percent <= core::RangeOf(key).most; percent += core::RangeOf(key).step) {
        const float now = After(1, true, percent, 2);
        Check(std::abs(now - 1 - percent / 100) < 1e-4f && now < decima::RunRate::kMost, "every step of the menu is the pace that it says, and one that the game is given");
        Check(After(now, false, percent, 2) == 1, "and lets go of the game's own pace to the last bit");
    }
    Check(After(1.3f, true, 0, 2) == 1, "0 % is the game's own pace, also when he chooses it on the way");
    Check(std::abs(After(1.6f, true, 20, 2) - 1.2f) < 1e-4f, "a lower choice slows him down");
    Check(ds2::PaceNow(1, true, 60, 5) < 1.06f && ds2::PaceNow(1.2f, true, 60, -1) == 1.2f, "a long frame is no jump, and no time is no change");
}
