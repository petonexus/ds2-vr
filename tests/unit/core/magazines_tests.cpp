// The mod's own magazine in a picture that is made between two pairs: it has to stay in the glove, which is on its way there too.
#include "core/magazines.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: magazines: %s\n", why);
    std::exit(1);
}

// A hand that goes to the right at 1 m/s and turns at 300 degrees/s, and what it holds.
core::Pose Hand(float seconds) {
    const float half = 300 * .01745329f * seconds / 2;
    return {{0, 0, std::sin(half), std::cos(half)}, {seconds, 1.2f, -.4f}};
}
core::Magazines Held(float seconds) {
    const auto hand = Hand(seconds);
    core::Magazines out{7, false, core::Pose{hand.orientation, hand.position + core::Rotate(hand.orientation, {.013f, .056f, -.008f})}, {}};
    out.empty = core::Pose{{}, {.3f, 1 - 4.905f * seconds * seconds, -.5f}};
    return out;
}

}  // namespace

int main() {
    constexpr float kPair = 1 / 28.f;
    const auto before = Held(0), newest = Held(kPair);
    float newest_off = 0, off = 0;
    for (const float part : {1 / 3.f, 2 / 3.f, 1.f}) {
        const auto there = *Held(part * kPair).fresh;
        const auto shown = core::Between(before, newest, part);
        off = std::max(off, core::Length(shown.fresh->position - there.position));
        newest_off = std::max(newest_off, core::Length(newest.fresh->position - there.position));
        Check(std::abs(shown.empty->position.y - Held(part * kPair).empty->position.y) < .003f, "the one that falls goes on falling");
        Check(shown.pickup == 7, "it is the same magazine");
    }
    std::printf("from the glove: %.1f mm at most, and %.1f where the newest pair has it\n", off * 1000, newest_off * 1000);
    Check(off < .001f, "a magazine stays in a quick hand");

    auto other = before;
    other.pickup = 6;
    Check(core::Length(core::Between(other, newest, .5f).fresh->position - newest.fresh->position) == 0, "another magazine is not drawn out into this one");
    other = before;
    other.fresh.reset();
    Check(core::Length(core::Between(other, newest, .5f).fresh->position - newest.fresh->position) == 0, "one that was just taken is where the hand is");
    other = newest;
    other.fresh.reset();
    Check(!core::Between(before, other, .5f).fresh, "one that is gone does not come back");
    return 0;
}
