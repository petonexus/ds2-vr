// A line defined by the observed barrel, tested at the existing binocular cue distance.
#include "core/gun_hand.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

namespace {
using namespace core;

struct Reading { Vec3 origin, axis; };
// Grip-local launch records of S074/124, one-handed and supported respectively.
// These are test inputs, never a per-weapon correction table.
constexpr std::array reference{
    Reading{{.01608551f, -.68954146f, -.01743746f}, {.03509f, -.99126f, .12720f}},
    Reading{{.01630f, -.68955f, -.02038f}, {.03544f, -.99183f, .12253f}},
    Reading{{-.02f, -.24f, -.05f}, {0, -1, 0}},  // shorter barrel with another origin
};

bool Follows(const Reading& sample, const Pose& hand) {
    const Pose head{{}, {0, 1.7f, 0}};
    const auto sight = GunSight(head, hand, BarrelLine{sample.origin, sample.axis});
    if (!sight) return false;
    const auto delta = sight->position - hand.position;
    const auto local = Rotate(Conjugate(hand.orientation), delta);
    const float error = Length(Cross(local - sample.origin, sample.axis));
    if (error >= .0001f) std::fprintf(stderr, "point is %.2f cm away from muzzle line\n", 100 * error);
    return error < .0001f && std::abs(Length(delta) - 15) < .0001f && Dot(local - sample.origin, sample.axis) > 0;
}
}  // namespace

int main() {
    constexpr float k = .70710678f;
    const core::Pose held{{k, 0, 0, k}, {.09f, 1.43f, -.36f}};
    const core::Pose tilted{core::Multiply({0, .17364818f, 0, .98480775f}, held.orientation), {-.03f, 1.29f, -.48f}};
    const core::Pose rolled{core::Multiply(held.orientation, {0, .38268343f, 0, .92387953f}), held.position};
    bool ok = true;
    for (const auto& line : reference) for (const auto& grip : {held, tilted, rolled}) ok &= Follows(line, grip);
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    for (const auto& bad : {core::BarrelLine{{}, {}}, core::BarrelLine{{nan, 0, 0}, {0, -1, 0}},
                            core::BarrelLine{{}, {0, 1, 0}}, core::BarrelLine{{}, {0, nan, 0}},
                            core::BarrelLine{{1, -16, 0}, {0, -1, 0}}}) {
        ok &= !core::GunSight({}, held, bad);
    }
    const core::BarrelLine short_barrel{{.1f, -.21f, 0}, {0, -1, 0}};
    const auto at = core::GunSight({}, held, short_barrel);
    const auto glanced = core::GunSight({{0, .17364818f, 0, .98480775f}, {-.1f, 0, 0}}, held, short_barrel);
    ok &= at && glanced && core::Length(at->position - glanced->position) < .0001f;
    return ok ? 0 : 1;
}
