#include "core/floor_reach.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "floor reach: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_floor.inl"
#else
    // Synthetic crouches with the controller just above the floor.
    constexpr float kEyes = 1.70f, kView = 1.96f;
    constexpr float kTried[][2] = {{.70f, .65f}, {.80f, .73f}, {.90f, .84f}};
#endif
    // The usual case lies 14 cm high. The hand closed on it at last some 33 cm over the ground, where the reach of 10 cm ends.
    constexpr float kCase = .144f, kTouch = .10f;
    for (const auto& [head, below] : kTried) {
        const float hand = head - below, before = hand + kView - kEyes, after = before - core::FloorDrop(hand, kEyes, kView);
        Check(before > kCase + kTouch, "a hand on his floor was out of the reach of a case on the ground");
        Check(after < kCase && after > hand, "now it is beside the case, and never under the ground");
    }
    // From the hip up the hand stays where it is: the holster, the magazine and the straps do not move.
    for (const float hand : {.80f, .86f, 1.2f, 1.7f}) Check(core::FloorDrop(hand, kEyes, kView) == 0, "nothing changes from the hip up");
    // On the way down the glove runs ahead of the hand, by less than its own speed again, and never jumps or turns back.
    float last = .81f;
    for (int i = 80; i >= -5; --i) {
        const float hand = i / 100.f, at = hand - core::FloorDrop(hand, kEyes, kView);
        const float step = last - at;
        Check(i == 80 || (step >= .0099f && step < .016f), "the way down is even");
        last = at;
    }
    // Nothing to ease where the view is no higher, and nothing without a floor.
    Check(core::FloorDrop(.05f, 1.75f, 1.72f) == 0, "a view under his own eyes");
    Check(core::FloorDrop(.05f, 1.65f, 1.54f) == 0, "a crouch by the stick");
    Check(core::FloorDrop(-1.5f, .02f, 1.92f) == 0 && core::FloorDrop(.05f, NAN, 1.92f) == 0 && core::FloorDrop(NAN, 1.65f, 1.92f) == 0,
          "no floor and no hand");
    Check(core::FloorDrop(.05f, 1.2f, 1.92f) == .40f, "a seated player gets a part of it");
}
