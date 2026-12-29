// The player chooses one eye even in motion. Exercise both ways the defaults reach the renderer.
#include "ds2/one_eye.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using namespace ds2::one_eye;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "one eye in motion: %s (%s)\n", why, Counted().why);
    std::exit(1);
}

Way Pair(float metres = 0, float angle = 0, bool follows = true) {
    decima::ViewFrustum eye{};
    eye.axis_forward = {std::sin(angle), std::cos(angle), 0};
    eye.axis_right = {std::cos(angle), -std::sin(angle), 0};
    eye.axis_up = {0, 0, 1};
    eye.position[1] = metres;
    constexpr std::array<core::Frustum, 2> fields{{{-1.2f, 1, -1, 1}, {-1, 1.2f, -1, 1}}};
    const auto way = Choose({eye, eye}, fields, follows);
    decima::EyeRecords pair{};
    Sent(pair);
    return way;
}

void InMotion() {
    Rest();
    Ready(false);
    for (int i = 0; i < 6; ++i) Check(Pair() == Way::Both, "both while the maker is unavailable");
    Ready(true);
    const auto first = Counted();
    Check(Pair() == Way::Left && Pair() == Way::Right, "one as soon as it is ready");
    Riding(true);
    Check(Pair() == Way::Left && Pair() == Way::Right, "one on a ride");
    Riding(false);
    const Line hand{{{.2f, -.5f, 0}, {.25f, -.3f, -.42f}}};
    Arms(GetTickCount64(), {&hand, 1}, true, 3.f);
    Check(Pair() == Way::Left && Pair() == Way::Right, "one with a quick hand in view");
    Sleep(5);
    Check(Pair(.2f) == Way::Left && Pair(.4f) == Way::Right, "one while walking");
    Sleep(5);
    Check(Pair(.4f, 1) == Way::Left && Pair(.4f, 2) == Way::Right, "one through a fast turn");
    Rained(GetTickCount64());
    Check(Pair() == Way::Left && Pair() == Way::Right, "one in rain too");
    Check(Counted().single == first.single + 12 && Counted().both == first.both, "no transition to both");
    Missed();
    for (int i = 0; i < 4; ++i) Check(Pair() == Way::Both, "recover after a missing picture");
    Check(Pair() == Way::Left, "resume after four pairs");
    Check(Pair(0, 0, false) == Way::Both, "start again at a cut");
    for (int i = 0; i < 3; ++i) Check(Pair() == Way::Both, "build both histories");
    Check(Pair() == Way::Left, "the cut costs just four pairs");
    Rained(0);
}

}  // namespace

int main() {
    SetEnvironmentVariableW(L"DS2VR_ONE_EYE", L"1");
    SetEnvironmentVariableW(L"DS2VR_OWN_FRAMES", L"1");
    Check(Begin(), "one eye requested");
    InMotion();
    live::Host host{};
    host.value = [](const char* name, double start) -> const std::atomic<double>* {
        static std::atomic<double> single;
        if (std::strcmp(name, "own.single")) return nullptr;
        single = start;
        return &single;
    };
    Hear(&host);
    InMotion();
    return 0;
}
