// A physical squeeze can occur near the top of a floor case while the fingers still ease closed.
#include "core/hand_curl.h"
#include "core/hand_grab.h"

#include <cmath>
#include <cstdio>

namespace {
using namespace core;
constexpr std::uint64_t selected = (1ull << 60) + 47;
bool Lift(unsigned frame) {
    CurlSmoother fingers;
    HandGrab hand;
    fingers.Step(1000, {});
    hand.Feel(1000, 0, 0);
    unsigned caught = 0, drawn = 0;
    for (unsigned dt = frame; dt <= 132; dt += frame) {
        const auto curl = fingers.Step(1000 + dt, {0, 1, 0});
        hand.Feel(1000 + dt, curl.grip, curl.index, true, 1, 0);
        if (!drawn && curl.grip > .7f) drawn = dt;
        const Vec3 palm{0, 0, .36f + .002f * dt};
        if (CargoWithinReach(palm, {}) && hand.Select(1000 + dt, selected)) {
            if (caught) return false;
            caught = dt;
            hand.Asked(1000 + dt, selected);
        }
    }
    std::fprintf(stderr, "%u ms sampling: first contact %u ms, visual close %u ms\n", frame, caught, drawn);
    return caught == frame && drawn > 45 && !hand.Reaching(1140) && hand.Controls(selected);
}

bool RawOpen() {
    HandGrab hand;
    hand.Feel(1000, 0, 0);
    hand.Feel(1020, .88f, 0, true, 1, 0);
    if (!hand.Select(1020, selected)) return false;
    hand.Feel(1040, .79f, 0, true, 0, 0);
    // A refused pickup cannot continue making requests after the actual controller opens.
    return !hand.Reaching(1040) && !hand.Select(1040, selected) && !hand.selected();
}

bool InFlight() {
    HandGrab hand;
    hand.Feel(1000, 0, 0);
    hand.Feel(1022, 1, 0);
    if (!hand.Select(1022, selected)) return false;
    hand.Asked(1024, selected);
    hand.Feel(1044, 0, 0);
    hand.LetsGo(1044, false);
    hand.Feel(1066, 1, 0);
    if (hand.Select(1066, selected + 1)) return false;
    return !hand.LetsGo(1120, true, 1) && hand.Controls(selected) && !hand.Controls(selected + 1);
}

bool Loss() {
    HandGrab hand;
    hand.Feel(1000, 0, 0);
    hand.Feel(1022, .5f, 0, true, 1, 0);
    hand.Feel(1033, .8f, 0, true, std::nanf(""), 0);
    hand.Feel(1044, .84f, 0, true, 1, 0);
    const bool ignored = !hand.Reaching(1044);
    hand.Feel(1066, .28f, 0, true, 0, 0);
    hand.Feel(1088, .22f, 0, true, 1, 0);
    return ignored && hand.Reaching(1088);
}
}  // namespace

int main() {
    bool ok = true;
    for (const unsigned frame : {11u, 16u, 22u, 33u}) ok &= Lift(frame);
    const bool open = RawOpen(), pending = InFlight(), loss = Loss();
    if (!open) std::fprintf(stderr, "stale visual grip still reaches after opening\n");
    if (!pending) std::fprintf(stderr, "another item took over during the first hand pickup\n");
    if (!loss) std::fprintf(stderr, "pressure or regrip mismatch\n");
    return ok && open && pending && loss ? 0 : 1;
}
