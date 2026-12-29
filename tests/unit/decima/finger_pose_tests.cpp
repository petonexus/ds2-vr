#include "decima/finger_pose.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace {
using namespace decima;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "finger pose: %s\n", why);
    std::exit(1);
}

float Apart(core::Quat a, core::Quat b) {
    const float dot = std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w);
    return 2 * std::acos(std::fmin(dot, 1.0f)) * 180 / std::numbers::pi_v<float>;
}

void Roles() {
    Check(FingerRole("050thumb") == 0 && FingerRole("042index") == 5 && FingerRole("030middle") == 6 && FingerRole("021ring") == 10 &&
          FingerRole("012pinky") == 14, "each joint of a finger has its place");
    Check(FingerRole("000handsub") == -1 && FingerRole("040middle") == -1 && FingerRole("043index") == -1 && FingerRole("04") == -1 &&
          FingerRole("") == -1, "no other joint is a finger");
}

void Bends() {
    const auto open = FingersAt({}), fist = FingersAt({1, 1, 1}), trigger = FingersAt({1, 0, 0}), grip = FingersAt({0, 1, 0});
    for (std::size_t finger = 0; finger < kFingers; ++finger) {
        const bool others = finger == kMiddleFinger || finger == kRingFinger || finger == kLittleFinger;
        for (std::size_t joint = 0; joint < 3; ++joint) {
            const auto q = fist[finger][joint];
            Check(std::abs(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w - 1) < 0.0001f, "every orientation is a rotation");
            Check(Apart(trigger[finger][joint], (finger == kIndexFinger ? fist : open)[finger][joint]) < 0.1f, "the trigger closes only the index finger");
            Check(Apart(grip[finger][joint], (others ? fist : open)[finger][joint]) < 0.1f, "the grip closes the middle, ring and little finger");
        }
        Check(Apart(open[finger][1], fist[finger][1]) > 20, "closing a finger bends its middle joint");
    }
    const auto apart = FingersAt({.5f, .5f, .5f, -.5f, .5f});
    for (std::size_t joint = 0; joint < 3; ++joint) {
        Check(Apart(apart[kRingFinger][joint], open[kRingFinger][joint]) < .1f && Apart(apart[kLittleFinger][joint], fist[kLittleFinger][joint]) < .1f,
              "the ring and the little finger can go by themselves");
    }
    const auto up = FingersAt(core::kThumbUpCurl), half = FingersAt({1, 1, -.5f}), past = FingersAt({1, 1, -3});
    for (std::size_t finger = kIndexFinger; finger < kFingers; ++finger)
        for (std::size_t joint = 0; joint < 3; ++joint) Check(Apart(up[finger][joint], fist[finger][joint]) < .1f, "under a raised thumb there is a fist");
    // The bones run along Y. The index finger's first joint says where the fingers point and which side of the hand is the thumb's.
    const auto along = [](core::Quat q) { return core::Rotate(q, {0, 1, 0}); };
    const auto fingers = along(open[kIndexFinger][0]);
    const auto aside = [&](core::Vec3 way) { return core::Length(way - fingers * core::Dot(way, fingers)); };
    const auto raised = along(core::Multiply(core::Multiply(up[kThumb][0], up[kThumb][1]), up[kThumb][2]));
    Check(core::Dot(raised, fingers) < .4f && aside(raised) > .9f, "it stands away from the fingers' way");
    Check(core::Dot(along(up[kThumb][0]), along(open[kThumb][0])) > .85f, "to the side that the open thumb leans to");
    Check(core::Dot(raised, along(core::Multiply(core::Multiply(fist[kThumb][0], fist[kThumb][1]), fist[kThumb][2]))) < 0, "and not down over the fist");
    Check(Apart(half[kThumb][0], open[kThumb][0]) > 10 && Apart(half[kThumb][0], up[kThumb][0]) > 10, "it goes there evenly");
    for (std::size_t joint = 0; joint < 3; ++joint) Check(Apart(past[kThumb][joint], up[kThumb][joint]) < .1f, "and no farther");
    float before = -1;
    for (float part = 0; part <= 1.001f; part += 0.1f) {
        const float gone = Apart(open[kIndexFinger][0], FingersAt({part, 0, 0})[kIndexFinger][0]);
        Check(gone > before && gone - before < 8, "the finger follows the trigger all the way, evenly");
        before = gone;
    }
}

}  // namespace

int main() {
    Roles();
    Bends();
}
