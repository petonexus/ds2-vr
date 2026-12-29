// The hint that says how to let go of a rope, from the moment the player holds one.
#include "ds2/ride_hint.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "rope hint: %s\n", why);
    std::exit(1);
}

struct Rope {
    ds2::RopeHint hint;
    int player = 0;
    std::uint64_t now = 5000;
    unsigned ms = 11;
    bool held = false, native = false, coming = false, pressed = false, seen = true;
    int reads = 0;
    bool Step() {
        now += ms;
        return hint.Follow(seen ? &player : nullptr, now, native, coming, pressed, [&](const void*) { ++reads; return held; });
    }
    // How long it takes to show, or 0 when it does not in `total`.
    unsigned Until(unsigned total) {
        for (unsigned t = ms; t <= total; t += ms) {
            if (Step()) return t;
        }
        return 0;
    }
    bool Always(unsigned total) {
        for (unsigned t = 0; t < total; t += ms) {
            if (!Step()) return false;
        }
        return true;
    }
};

}  // namespace

int main() {
    for (const unsigned ms : {8u, 11u, 14u, 33u}) {
        Rope rope;
        rope.ms = ms;
        Check(!rope.Until(1000), "nothing without a rope");
        rope.held = true;
        const auto shows = rope.Until(300);
        Check(shows && shows <= 100 + 2 * ms, "it shows as soon as the rope is in his hands");
        Check(rope.Always(53000), "and for as long as the grip stays closed");
        rope.pressed = true;
        Check(!rope.Until(200), "the press takes it away");
        rope.pressed = rope.held = false;
        Check(!rope.Until(1000), "and it stays away once the rope is gone");
        rope.held = true;
        Check(rope.Until(300) != 0, "the next rope has it again");
        rope.pressed = true;
        rope.Step();
        rope.pressed = false;
        Check(!rope.Step() && rope.Until(300), "a press that let nothing go brings it back");

        rope.native = true;
        Check(!rope.Until(2000), "the game's own prompt has the place");
        rope.native = false;
        rope.coming = true;
        const auto waited = rope.Until(2000);
        Check(waited >= ds2::RideHint::kNativeFirstMs && waited <= ds2::RideHint::kNativeFirstMs + 2 * ms, "and time to come back");
        rope.seen = false;  // a menu, the panel, another camera or a lost controller
        Check(!rope.Until(500), "nothing over a menu");
        rope.seen = true;
        rope.coming = false;
        Check(!rope.Step() && rope.Until(300), "it returns after one, and asks again first");
        rope.now += 400;
        Check(!rope.Step() && rope.Until(300), "a stall asks again too");
    }
    Rope passing;
    passing.held = true;
    passing.Step();
    passing.held = false;
    Check(!passing.Until(500), "a state that passes in one reading shows nothing");
    passing.reads = 0;
    passing.Until(1000);
    Check(passing.reads <= 25, "the game's memory is read 25 times a second, not once a frame");
}
