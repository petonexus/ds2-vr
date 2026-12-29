// The side that pulls shakes, more as he comes nearer to the fall, and the other hand is still.
#include "core/lean_pull.h"

#include <cstdio>

#include "core/body_request.h"

namespace {

int failures = 0;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "lean pull: %s\n", why);
    ++failures;
}

void Feels() {
    const core::Motors steps{.001f, .002f};
    core::LeanPull lean;
    std::uint64_t now = 1000;
    for (const float little : {0.f, .013f, -.3f, .49f}) {
        lean.Follow(now += 11, little);
        Check(!lean.side() && lean.Over(steps) == steps, "a walk that stays well below half of the way shakes nothing of its own");
    }
    float last = 0;
    for (const float more : {.5f, .6f, .75f, .9f, 1.f}) {
        lean.Follow(now += 11, more);
        const auto felt = lean.Over(steps);
        Check(lean.side() == 1 && felt.left == 0 && core::Felt(felt.right) > last + .04f, "the right hand feels it more and more, and the left one nothing");
        last = core::Felt(felt.right);
    }
    Check(last > .85f && last < .95f, "at the fall it is strong");
    lean.Follow(now += 11, .45f);
    Check(lean.side() == 1, "it does not come and go around its first mark");
    lean.Follow(now += 11, -.45f);
    Check(!lean.side(), "a small lean to the other side is a new one");
    lean.Follow(now += 11, -.8f);
    Check(lean.side() == 0 && lean.Over(steps).right == 0 && lean.Over(steps).left > 0, "which then shakes the left hand alone");
    Check(lean.Over({1, 1}) == core::Motors{1, 0}, "never weaker than the game's own on that side");
    lean.Follow(now += 200, {});
    Check(lean.side() == 0, "one missing word changes nothing");
    lean.Follow(now += 100, {});
    Check(!lean.side() && lean.Over(steps) == steps, "and then it is over");
    lean.Follow(now += 11, .9f);
    Check(lean.Fresh(now + 400) && !lean.Fresh(now + 600), "nor does it go on where nobody asks");
}

void Reads() {
    using core::BalanceLean;
    Check(BalanceLean(R"({"ok": true, "vehicle": false, "weapon": true, "lean": -0.625, "bare": false})") == -.625f, "the side and the size, with a gun out too");
    Check(BalanceLean(R"({"ok": true, "vehicle": false, "lean": 1})") == 1.f, "the most there is");
    for (const auto* text : {R"({"ok": true, "vehicle": false})", R"({"ok": true, "vehicle": true, "lean": 0.7})", R"({"ok": true, "vehicle": false, "lean": 7})",
                             R"({"ok": true, "vehicle": false, "lean": x})", R"({"ok": true, "vehicle": false, "lean": 0.7)"})
        Check(!BalanceLean(text), "and nothing else");
}

void Shows() {
    const core::Pose head{{}, {.1f, 1.7f, .2f}};
    for (const std::size_t side : {0u, 1u}) {
        const auto plane = core::LeanLight(head, side);
        const auto way = plane.pose.position - head.position;
        Check((way.x > 0) == (side == 1) && std::abs(way.x) > .5f && way.z < -1.2f && way.y < 0, "the light is on the side that pulls, before him");
        const auto front = core::Rotate(plane.pose.orientation, {0, 0, 1});
        Check(core::Dot(front, way) < -.99f * core::Length(way), "and faces him");
    }
}

}  // namespace

int main() {
    Feels();
    Reads();
    Shows();
    if (!failures) std::puts("lean pull: ok");
    return failures ? 1 : 0;
}
