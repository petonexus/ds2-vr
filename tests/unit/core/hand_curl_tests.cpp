#include "core/hand_curl.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "hand curl: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    core::CurlSmoother fingers;
    const auto first = fingers.Step(1000, {0.25f, 1, 0});
    Check(first.index == 0.25f && first.grip == 1 && first.thumb == 0, "a hand that has just been found starts where the controller is");

    float before = 0;
    for (std::uint64_t now = 1016; now <= 1240; now += 16) {
        const float thumb = fingers.Step(now, {0.25f, 1, 1}).thumb;
        Check(thumb > before && thumb - before < 0.32f, "a touch brings the thumb down over several frames, always onward");
        before = thumb;
    }
    Check(before > 0.98f, "and it is there within a quarter of a second");

    core::CurlSmoother coarse, fine;
    coarse.Step(0, {});
    fine.Step(0, {});
    for (std::uint64_t now = 10; now < 60; now += 10) fine.Step(now, {1, 0, 0});
    Check(std::abs(coarse.Step(60, {1, 0, 0}).index - fine.Step(60, {1, 0, 0}).index) < 0.0001f, "the rate of the game does not change the speed");

    const auto held = fingers.Step(1240, {0, 0, 0});
    Check(held.thumb == before && fingers.Step(1200, {0, 0, 0}).thumb == before, "the same moment or an older one moves nothing");
    Check(fingers.Step(5000, {-1, 2, 0}).grip == 1 && fingers.Step(9000, {-1, 2, 0}).index == 0, "a finger goes no further than open or closed");
    for (std::uint64_t now = 9016; now <= 9400; now += 16) {
        const auto up = fingers.Step(now, core::kThumbUpCurl);
        Check(up.thumb < 0 && up.thumb >= -1, "a thumb rises from the controller");
        before = up.thumb;
    }
    Check(before < -.95f && fingers.Step(20000, {0, 0, -3}).thumb == -1, "until it stands, and no further");
    fingers.Reset();
    Check(fingers.Step(9001, {1, 0, 1}).thumb == 1, "a hand found again does not close from where it was lost");
}
