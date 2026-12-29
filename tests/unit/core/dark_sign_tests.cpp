// The sign in the dark after a defeat: when it comes, how it breathes, and how often the heart is felt.
#include "core/dark_sign.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "dark sign: %s\n", what);
    std::exit(1);
}

using core::DarkSign;

void TestWhenItComes() {
    DarkSign sign;
    Check(!sign.Follow(false, 5000), "in the light there is none");
    Check(!sign.Follow(true, 5000) && !sign.Follow(true, 5000 + DarkSign::kWaitMs - 1), "a short dark needs none");
    const auto first = sign.Follow(true, 5000 + DarkSign::kWaitMs);
    Check(first && first->light == 0 && first->breath == 0 && !first->longer, "it comes up from nothing");
    const auto half = sign.Follow(true, 5000 + DarkSign::kWaitMs + DarkSign::kRiseMs / 2);
    Check(half && half->light > .4f && half->light < .6f, "slowly");
    const auto up = sign.Follow(true, 5000 + DarkSign::kWaitMs + DarkSign::kRiseMs);
    Check(up && up->light == 1, "and is all there then");
    Check(!sign.Follow(false, 9000), "the light that comes back is the game's own, so the sign is gone at once");
    Check(!sign.Follow(true, 9010), "and the next dark waits again");
}

void TestBreathAndWords() {
    DarkSign sign;
    sign.Follow(true, 0);
    const auto start = DarkSign::kWaitMs;
    const auto deep = sign.Follow(true, start + DarkSign::kBreathMs / 2), out = sign.Follow(true, start + DarkSign::kBreathMs);
    Check(deep && deep->breath > .99f && out && out->breath < .01f, "one breath goes in and out");
    const auto before = sign.Follow(true, DarkSign::kLongMs - 1), after = sign.Follow(true, DarkSign::kLongMs);
    Check(before && !before->longer && after && after->longer, "after a while the words say that it is nearly over");
}

void TestHeart() {
    DarkSign sign;
    sign.Follow(true, 0);
    int beats = 0;
    for (std::uint64_t now = 11; now < DarkSign::kWaitMs + 10 * DarkSign::kBeatMs; now += 11) {
        const auto shown = sign.Follow(true, now);
        if (!shown || !shown->beat.Any()) continue;
        Check(shown->beat == DarkSign::kBeat, "the same beat each time");
        ++beats;
    }
    Check(beats >= 9 && beats <= 10, "one beat for each time of the heart, though many frames look");
    Check(DarkSign::kBeat.amplitude < .3f && DarkSign::kBeat.again_ms + DarkSign::kBeat.second_ms < DarkSign::kBeatMs / 2, "quiet, with a rest after it");
}

void TestClock() {
    DarkSign sign;
    sign.Follow(true, 50000);
    Check(sign.Follow(true, 60000).has_value() && !sign.Follow(true, 100), "a clock that starts over starts the wait over");
}

}  // namespace

int main() {
    TestWhenItComes();
    TestBreathAndWords();
    TestHeart();
    TestClock();
    return 0;
}
