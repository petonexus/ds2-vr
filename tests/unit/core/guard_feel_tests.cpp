#include "core/guard_feel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "guard feel: %s\n", what);
    std::exit(1);
}

// The four close blows that his sessions recorded with the guard up, as the game pushed him in the world. All were softened.
constexpr core::Vec3 kRecorded[]{
    {0.3461f, 0.9373f, 0.04026f}, {0.02684f, 0.1828f, -0.9828f}, {0.3132f, -0.2872f, -0.9052f}, {-0.9385f, -0.3453f, 0}};

// The same push in the axes of a body that faces `turn` radians to the left of the world's north.
core::Vec3 InBody(core::Vec3 world, float turn) {
    return {world.x * std::cos(turn) + world.y * std::sin(turn), world.y * std::cos(turn) - world.x * std::sin(turn), world.z};
}

bool Same(const core::Tick& a, const core::Tick& b) { return std::abs(a.amplitude - b.amplitude) < 1e-4f && a.ms == b.ms; }

void TestSide() {
    for (const auto push : kRecorded) {
        for (int step = 0; step < 8; ++step) {
            const auto felt = InBody(push, step * std::numbers::pi_v<float> / 4);
            const auto [left, right] = core::GuardTicks({felt});
            Check(left.Any() && right.Any(), "both hands feel it");
            Check(left.rank == core::TickRank::Blow && right.rank == core::TickRank::Blow, "and it goes before all else");
            Check(felt.x < 0 ? right.amplitude > left.amplitude : left.amplitude > right.amplitude,
                  "stronger on the side that it came from, which is where it does not push to");
            Check(std::max(left.amplitude, right.amplitude) > 0.65f && std::max(left.amplitude, right.amplitude) < 0.75f,
                  "as strong as its push says");
        }
    }
    const auto [left, right] = core::GuardTicks({{1, 0, 0}});
    Check(left.amplitude > 3 * right.amplitude, "a blow right from the left is hardly felt by the right hand");
    const auto front = core::GuardTicks({{0, -1, 0}}), above = core::GuardTicks({{0.01f, 0, -1}});
    Check(Same(front[0], front[1]) && Same(above[0], above[1]), "from the front or from above both feel the same");
}

void TestStrength() {
    const auto soft = core::GuardTicks({{0, -0.3f, 0}}), hard = core::GuardTicks({{0, -2, 0}}), huge = core::GuardTicks({{0, -28, 0}});
    Check(soft[0].amplitude > 0.5f && hard[0].amplitude > soft[0].amplitude + 0.2f, "a harder blow is felt more");
    Check(huge[0].amplitude == 1, "and no more than a controller can do");
}

void TestTaps() {
    for (const auto push : kRecorded) {
        const auto softened = core::GuardTicks({push}), stopped = core::GuardTicks({push, true});
        Check(!softened[0].again_ms && !softened[1].again_ms, "one tap for a blow that was only softened");
        Check(stopped[0].again_ms > stopped[0].ms && stopped[0].again_ms == stopped[1].again_ms, "two for one that was stopped");
    }
}

void TestOncePerBlow() {
    core::GuardFeel feel;
    Check(!feel.Take(1000)[0].Any(), "nothing without a blow");
    Check(feel.Hit(1000, {kRecorded[0]}) && !feel.Hit(1016, {kRecorded[0]}), "one blow, told twice, is one pulse");
    Check(feel.Take(1010)[0].Any() && !feel.Take(1020)[0].Any(), "and is felt once");
    Check(feel.Hit(1000 + core::GuardFeel::kRestMs, {kRecorded[1]}) && feel.Take(990)[0].Any(), "the next blow is felt again");
    Check(feel.Hit(2000, {kRecorded[2]}) && !feel.Take(2001 + core::GuardFeel::kLateMs)[0].Any(), "a blow that nobody took in time is over");
    core::GuardFeel all;
    std::uint64_t now = 5000;
    for (const auto push : kRecorded) Check(all.Hit(now += 400, {push}) && all.Take(now + 5)[1].Any(), "each blow gives one pulse");
}

}  // namespace

int main() {
    TestSide();
    TestStrength();
    TestTaps();
    TestOncePerBlow();
    return 0;
}
