// Which way the arrow on the watch points, and how the distance is written (#139).
#include "core/goal_arrow.h"
#include "core/goal_pulse.h"
#include "core/spotter.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "goal arrow: %s\n", why);
    std::exit(1);
}

constexpr float kDegree = std::numbers::pi_v<float> / 180;

// A screen before a head that looks `left` degrees to the left of -Z, tilted up to eyes that look down on it from `below`.
core::Pose Screen(float left, float below) {
    const core::Quat yaw{0, std::sin(left * kDegree / 2), 0, std::cos(left * kDegree / 2)};
    const core::Quat pitch{std::sin(-below * kDegree / 2), 0, 0, std::cos(below * kDegree / 2)};
    return {core::Multiply(yaw, pitch), {3, 1, 2}};
}

float Degrees(const core::Pose& screen, core::Vec3 to) {
    const auto turn = core::GoalTurn(screen, to);
    Check(turn.has_value(), "a goal far enough away has a way");
    return *turn / kDegree;
}

bool Near(float a, float b) { return std::abs(std::remainder(a - b, 360.f)) < .01f; }

}  // namespace

int main() {
    core::Spotter seen;
    Check(!seen.Sample(0, -1, true) && !seen.Sample(1, 360, true), "no direction without a real bearing");
    Check(seen.Sample(10, 90, true) && seen.Direction(0) == 6u && seen.Direction(90) == 0u &&
          seen.Direction(180) == 18u && seen.Direction(270) == 12u, "east stays east through head turns");
    Check(!seen.Sample(1410, 90, true) && !seen.Sample(1420, 90, true), "no stale replay");
    Check(seen.Sample(1430, 359, true) && seen.Direction(1) == 0u, "north wraps");
    Check(!seen.Sample(1440, 359, false) && !seen.Sample(1450, 359, true), "a menu cancels the cue");
    Check(seen.Sample(1460, 45, true) && !seen.Sample(1000, 45, true), "discard a reversed clock");
    core::GoalPulse pulse;
    const auto pointingAt = [](int step) { return core::GoalArrow{true, false, step, 100}; };
    Check(!pulse.Point(10, 42, pointingAt(6)).Any() && !pulse.Point(20, 42, pointingAt(71)).Any(), "ignore a brief crossing");
    const auto tap = pulse.Point(90, 42, pointingAt(0));
    Check(tap.Any() && core::StrongerTick(tap, {.2f, 25}).amplitude == .2f, "one low-priority tick across north");
    Check(!pulse.Point(150, 42, pointingAt(3)).Any() && !pulse.Point(220, 42, pointingAt(0)).Any() &&
          !pulse.Point(300, 42, pointingAt(0)).Any(), "no repeat on a steady hand or edge jitter");
    Check(!pulse.Point(310, 42, pointingAt(4)).Any() && !pulse.Point(330, 42, pointingAt(2)).Any() &&
          pulse.Point(400, 42, pointingAt(1)).Any(), "leaving and coming back earns a new tick");
    Check(!pulse.Point(420, 42, {true, true}).Any() && !pulse.Point(520, 0, pointingAt(0)).Any(), "no bearing at the goal or without an order");
    Check(!pulse.Point(530, 42, pointingAt(0)).Any() && !pulse.Point(600, 43, pointingAt(0)).Any() &&
          !pulse.Point(850, 43, pointingAt(0)).Any() && !pulse.Point(20, 43, pointingAt(0)).Any(), "new goal, missing samples and clock reset");
    // The room: +X right, -Z ahead.
    for (const float below : {0.f, 32.f, 70.f}) {
        const auto ahead = Screen(0, below);
        Check(Near(Degrees(ahead, {0, 0, -50}), 0), "ahead is up, however far the screen is tilted");
        Check(Near(Degrees(ahead, {50, 0, 0}), 90), "his right is a quarter clockwise");
        Check(Near(Degrees(ahead, {-50, 0, 0}), -90), "his left the other way");
        Check(Near(Degrees(ahead, {0, 0, 50}), 180), "and behind is down");
        Check(Near(Degrees(ahead, {30, 200, -30}), 45), "a goal on a mountain points along the floor");
        Check(Near(Degrees(Screen(90, below), {0, 0, -50}), 90), "once he looks to the left, what was ahead is to his right");
        Check(Near(Degrees(Screen(-30, below), {0, 0, -50}), -30), "and to the right, to his left");
    }
    Check(!core::GoalTurn(Screen(0, 0), {.4f, 30, -.4f}), "right under the goal no way is better than another");

    Check(core::GoalRounded(7.4f) == 7 && core::GoalRounded(99.4f) == 99, "single metres near by");
    Check(core::GoalRounded(343.f) == 340 && core::GoalRounded(994.f) == 990, "then tens");
    Check(core::GoalRounded(996.f) == 1000 && core::GoalRounded(1249.f) == 1200 && core::GoalRounded(12'960.f) == 13'000, "then tenths of a kilometre");
    using enum core::UiLanguage;
    Check(core::GoalDistance(340, English) == "340 m" && core::GoalDistance(340, Portuguese) == "340 m", "metres");
    Check(core::GoalDistance(1200, English) == "1.2 km" && core::GoalDistance(1200, Portuguese) == "1,2 km", "kilometres");
    Check(core::GoalDistance(13'000, English) == "13.0 km", "with a zero too, so the width stays");

    const auto screen = Screen(0, 0);
    const auto toward = [](float degrees) { return core::Vec3{50 * std::sin(degrees * kDegree), 0, -50 * std::cos(degrees * kDegree)}; };
    auto arrow = core::ArrowTo(screen, toward(90), 50, 0, {});
    Check(arrow.shown && !arrow.here && arrow.step == 18 && arrow.metres == 50, "a goal 50 m to the right");
    Check(core::ArrowTo(screen, toward(-5), 50, 0, {}).step == 71, "a little to the left is the last step of the turn");
    Check(core::ArrowTo(screen, toward(93), 50, 0, arrow) == arrow, "a head that trembles changes nothing");
    Check(core::ArrowTo(screen, toward(95), 50, 0, arrow).step == 19, "a real turn does");
    const auto last = core::ArrowTo(screen, toward(-5), 50, 0, {});
    Check(core::ArrowTo(screen, toward(-2), 50, 0, last).step == 71 && core::ArrowTo(screen, toward(0), 50, 0, last).step == 0,
          "also over the end of the turn");

    const auto inside = core::ArrowTo(screen, toward(90), 24, 25, arrow);
    Check(inside.shown && inside.here && !inside.step, "inside the area it says so, with no arrow");
    Check(!core::ArrowTo(screen, toward(90), 26, 25, arrow).here, "and outside it does not");
    Check(!core::ArrowTo(screen, toward(90), 0, 0, {}).here, "a goal with no area is never `here`");
    Check(!core::ArrowTo(screen, toward(0), NAN, 0, arrow).shown && !core::ArrowTo(screen, toward(0), 2e5f, 0, arrow).shown,
          "a distance that cannot be is none");
    std::puts("goal arrow: ok");
}
