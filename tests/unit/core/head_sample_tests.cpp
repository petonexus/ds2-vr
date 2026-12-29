// Where the head is, relative to the first tracked pose: centered together in rotation and position, anew after a gap.
#include "core/head_sample.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "head sample: %s\n", what);
    std::exit(1);
}

bool Near(core::Quat a, core::Quat b) {
    return std::abs(a.x - b.x) < 0.00001f && std::abs(a.y - b.y) < 0.00001f &&
           std::abs(a.z - b.z) < 0.00001f && std::abs(a.w - b.w) < 0.00001f;
}

bool Near(core::Vec3 a, core::Vec3 b) { return core::Length(a - b) < 0.00001f; }

void Centered() {
    core::HeadCenter center;
    constexpr auto base = core::Quat{0, 0.70710678f, 0, 0.70710678f};
    constexpr auto pitch = core::Quat{0.25881905f, 0, 0, 0.96592583f};
    const auto moved = core::Multiply(base, pitch);
    const core::EyePair neutral{{base, {0.968f, 2, -3}}, {base, {1.032f, 2, -3}}};
    const auto opposite = core::Quat{-moved.x, -moved.y, -moved.z, -moved.w};
    const core::EyePair displaced{{moved, {1.008f, 2.015f, -2.98f}}, {opposite, {1.072f, 2.015f, -2.98f}}};
    Check(!center.Sample(10, false, neutral).rotation, "untracked poses cannot become neutral");
    const auto first = center.Sample(20, true, neutral);
    Check(first.time == 20 && first.rotation && Near(*first.rotation, {}) && first.position && Near(*first.position, {}),
          "the first tracked pose centers rotation and position together");
    const auto tracking = center.Sample(30, true, displaced);
    Check(tracking.rotation && Near(*tracking.rotation, pitch) && tracking.position &&
          Near(*tracking.position, {-0.02f, 0.015f, 0.04f}),
          "both eyes locate the same head and its displacement uses the neutral axes");
    const core::EyePair wide{{base, {0.94f, 2, -3}}, {base, {1.06f, 2, -3}}};
    const auto changed_ipd = center.Sample(35, true, wide);
    Check(changed_ipd.position && Near(*changed_ipd.position, {}), "changing IPD alone cannot move the head center");

    auto invalid = neutral;
    invalid.left.position.x = std::numeric_limits<float>::infinity();
    Check(!center.Sample(40, true, invalid).rotation, "invalid position releases the combined pose");
    const auto reacquired = center.Sample(50, true, displaced);
    Check(reacquired.rotation && Near(*reacquired.rotation, pitch) && reacquired.position &&
              Near(*reacquired.position, {-0.02f, 0.015f, 0.04f}) && center.centred() == 1,
          "a head that was lost for a moment comes back where it is, and the center stays");
    const core::Quat aside{0, 1, 0, 0};  // a quarter turn from the base
    const auto hitch = center.Sample(1050, true, {{aside, {0.968f, 2, -3}}, {aside, {1.032f, 2, -3}}});
    Check(hitch.rotation && Near(*hitch.rotation, base) && center.centred() == 1,
          "nor does a hitch of a second turn the world for a player who looks aside");
    const auto recentered = center.Sample(1051, true, neutral, 1);
    Check(recentered.rotation && Near(*recentered.rotation, {}) && recentered.position && Near(*recentered.position, {}),
          "a new reference-space epoch recalibrates even within a single packet lifetime");
    const auto resumed = center.Sample(1051 + core::kHeadsetAwayMs, true, displaced, 1);
    Check(resumed.rotation && Near(*resumed.rotation, pitch) && resumed.position && Near(*resumed.position, {}) &&
              center.centred() == 3, "a headset that was taken off and put on again starts centered, place and heading but not tilt");
    const core::Quat down{-0.70710678f, 0, 0, 0.70710678f};
    const auto below = core::HeadCenter().Sample(52, true, {{down, {0.968f, 2, -3}}, {down, {1.032f, 2, -3}}});
    Check(below.rotation && Near(*below.rotation, down), "a head that starts straight down has the heading of the room");

    core::HeadCenter rotation_only(false);
    const auto legacy = rotation_only.Sample(60, true, invalid);
    Check(legacy.rotation && Near(*legacy.rotation, {}) && !legacy.position,
          "rotation-only mode works even when the position is unavailable");
}

}  // namespace

int main() { Centered(); }
