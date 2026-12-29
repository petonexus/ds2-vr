// What the mod needs for the frames between two real pairs: where the head was, and room for them. The moments: pair_playout.
#include "core/made_frame.h"
#include "core/pair_pace.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++g_failures;
}

void Heads() {
    // The head looked a quarter to the left, then came round and went 10 cm to the right: what is ahead now was at its right.
    const float half = std::sqrt(.5f);
    const core::Pose then{{0, half, 0, half}, {1, 1.7f, 2}}, now{{}, {1.1f, 1.7f, 2}};
    const auto rows = core::SeenBefore(now, then);
    const auto at = [&](core::Vec3 p) {
        return core::Vec3{rows[0] * p.x + rows[1] * p.y + rows[2] * p.z + rows[3], rows[4] * p.x + rows[5] * p.y + rows[6] * p.z + rows[7],
                          rows[8] * p.x + rows[9] * p.y + rows[10] * p.z + rows[11]};
    };
    const auto ahead = at({0, .5f, -2});
    Check(core::Length(ahead - core::Vec3{2, .5f, .1f}) < 1e-5f, "a still point is found where the head before had it");
}

// The eye looks aside and goes 1 cm meanwhile, as in a quick look, past a rock that stands still 1 m away. The warp moves it from where the
// turn alone would have left it to where it is: the picture made on the way must show it as an eye on the way sees it.
void RockBeside() {
    const float half = 2 * .01745329252f;  // of 4 degrees
    const core::Pose then{{}, {0, 1.6f, 0}}, now{{0, std::sin(half), 0, std::cos(half)}, {.008f, 1.6f, -.006f}};
    const core::Vec3 rock{-.2f, 1.5f, -1};
    const auto seen = [&](const core::Quat& look, const core::Vec3& from) { return core::Rotate(core::Conjugate(look), rock - from); };
    const auto on = [](const core::Vec3& p) { return std::array{p.x / -p.z, p.y / -p.z}; };
    const auto p = seen(now.orientation, now.position);
    const auto rows = core::TurnedBefore(now, then);
    const core::Vec3 turned{rows[0] * p.x + rows[1] * p.y + rows[2] * p.z + rows[3], rows[4] * p.x + rows[5] * p.y + rows[6] * p.z + rows[7],
                            rows[8] * p.x + rows[9] * p.y + rows[10] * p.z + rows[11]};
    const auto newest = on(p), was = on(seen(then.orientation, then.position)), by_turn = on(turned);
    for (const float part : {1 / 3.f, 2 / 3.f, 1.f}) {
        const auto want = on(seen(now.orientation, core::PlaceAt(then.position, now.position, part)));
        float off = 0;
        for (const int i : {0, 1}) off = std::max(off, std::abs(newest[i] + (was[i] - by_turn[i]) * (1 - part) - want[i]) * 57.29578f);
        std::printf("a rock 1 m away, part %.2f: %.3f degrees beside its place\n", part, off);
        Check(off < .03f, "a rock goes past evenly while the head turns and moves");
    }
}

void EconomyAt80() {
    constexpr std::int64_t period = 12'500'000;
    Check(core::RefreshesPerPair(period) == 3, "80 Hz stays at three refreshes by default");
    core::QuadAt80(true);
    const auto every = core::RefreshesPerPair(period);
    Check(every == 4 && core::PairPulse::From(5, period, every).Limit(5.001) == 20,
          "optional 80 Hz pacing gives each real pair four refreshes");
    core::PairPace clock;
    double now = 5.0031;
    clock.Wait(now, core::PairPulse::From(5, period, every));
    for (int i = 0; i < 100; ++i) {
        now += .03;
        const double sent = 5 + std::floor((now - 5) * 80) / 80;
        now += clock.Wait(now, core::PairPulse::From(sent, period, every));
    }
    Check(std::abs(now - 10.0031) < .001, "an 80 Hz display paces 100 real pairs over five seconds");
    Check(core::RefreshesPerPair(12'490'000) == 4 && core::RefreshesPerPair(12'510'000) == 4 &&
              core::RefreshesPerPair(12'400'000) == 3 && core::RefreshesPerPair(12'600'000) == 3,
          "only periods that read as 80 Hz select the lower rate");
    Check(core::RefreshesPerPair(13'888'889) == 2 && core::RefreshesPerPair(11'111'111) == 3 &&
              core::RefreshesPerPair(8'333'333) == 4 && core::RefreshesPerPair(0) == 2,
          "changing headset frequency leaves economy automatically");
    core::TripleAt72(true);
    Check(core::RefreshesPerPair(period) == 4 && core::RefreshesPerPair(13'888'889) == 3,
          "both lower rates can be saved together");
    core::QuadAt80(false);
    Check(core::RefreshesPerPair(period) == 3 && core::RefreshesPerPair(13'888'889) == 3,
          "restoring the 80 Hz default preserves the 72 Hz choice");
    core::TripleAt72(false);
}

void ThirdRate() {
    using core::PairPace, core::PairPulse;
    const auto pulse = [](double now, unsigned every) {
        return PairPulse::From(5 + std::floor((now - 5) * 90) / 90, 11'111'111, every);
    };
    Check(core::RefreshesPerPair(13'888'889) == 2 && core::RefreshesPerPair(11'111'111) == 3 && core::RefreshesPerPair(8'333'333) == 4,
          "the mod's own frames ask for about 30 pairs a second at 72, 90 and 120 Hz");
    core::TripleAt72(true);
    Check(core::RefreshesPerPair(13'888'889) == 3 && core::RefreshesPerPair(12'500'000) == 3 &&
              core::RefreshesPerPair(11'111'111) == 3 && core::RefreshesPerPair(8'333'333) == 4,
          "the optional third refresh at 72 Hz leaves 80, 90 and 120 Hz unchanged");
    core::TripleAt72(false);
    Check(core::RefreshesPerPair(13'888'889) == 2, "turning off the 72 Hz option restores two refreshes per pair");
    Check(pulse(5.007, 3).Limit(5.008) == 30, "three refreshes at 90 Hz are 30 pairs a second");
    PairPace clock;
    double now = 5.007;
    Check(clock.Wait(now, pulse(now, 3)) == 0, "the first pair is never paced");
    for (int i = 0; i < 120; ++i) {
        now += .021;  // the game's own time for a pair, more than two refreshes would leave it
        const double delay = clock.Wait(now, pulse(now, 3));
        Check(delay >= 0 && delay <= 3 / 90. + 1e-7, "no wait longer than one pair");
        now += delay;
    }
    Check(std::abs((now - 5.007) - 360 / 90.) < .006, "three refreshes per pair without accumulating the time taken by the game");
    Check(std::abs(std::remainder(now - 5 - .0031, 1 / 90.)) < .0002, "the camera still follows a fresh pose");
}

// What the head did while its picture was on the way.
void WayOfTheHead() {
    const std::array<core::Vec3, 2> seen{{{-.03f, 1.7f, 0}, {.03f, 1.7f, 0}}};
    const auto gone = [&](core::Vec3 way) { return core::GoneOn(seen, {seen[0] + way, seen[1] + way}); };
    const auto left = [&](core::Vec3 way) { return core::Length(way - gone(way)[0]); };
    Check(core::Length(gone({.003f, 0, .002f})[0]) == 0, "the sway of a head that stands still leaves a pair's picture as it is");
    Check(left({.012f, -.004f, .01f}) < 1e-6f, "a picture goes all the way along with a head that leans");
    Check(std::abs(core::Length(gone({0, 0, -.06f})[1]) - .04f) < 1e-6f, "but not further than 4 cm");
    Check(core::Length(gone({.3f, 0, 0})[0]) == 0, "a place that was set anew is no way of the head");
    float jump = 0;
    for (int i = 0; i < 400; ++i) jump = std::max(jump, core::Length(gone({(i + 1) * 1e-4f, 0, 0})[0]) - core::Length(gone({i * 1e-4f, 0, 0})[0]));
    Check(jump < 3e-4f, "and a growing way moves nothing by a jump");
    // The head turns about its neck: each eye goes a way of its own.
    const auto turned = core::GoneOn(seen, {seen[0] + core::Vec3{.01f, 0, .012f}, seen[1] + core::Vec3{.01f, 0, .006f}});
    Check(core::Length(turned[0] - core::Vec3{.01f, 0, .012f}) < 1e-6f && core::Length(turned[1] - core::Vec3{.01f, 0, .006f}) < 1e-6f, "each eye goes its own way");
    // His neck goes less than the eyes then, and by the same share of its way.
    const auto nod = core::GoneOn<3>({seen[0], seen[1], {0, 1.6f, .1f}}, {seen[0] + core::Vec3{0, 0, -.006f}, seen[1] + core::Vec3{0, 0, -.006f}, {0, 1.6f, .098f}});
    Check(nod[0].z < 0 && nod[0].z > -.006f && std::abs(nod[2].z / nod[0].z - 1 / 3.f) < 1e-3f, "the neck goes by the eyes' share of its own way");
}

// A point on a hand that turns while the head turns and goes too: from where the newest eye has it to where the one before had it, but for its turn.
void HandThatTurns() {
    const auto about = [](core::Vec3 axis, float angle) { return core::Quat{axis.x * std::sin(angle / 2), axis.y * std::sin(angle / 2), axis.z * std::sin(angle / 2), std::cos(angle / 2)}; };
    const core::Pose eye{about({0, 1, 0}, .4f), {.02f, 1.6f, .1f}}, eye_before{about({.6f, .8f, 0}, .3f), {0, 1.58f, .12f}};
    const core::Pose hand{about({0, .6f, .8f}, 2.2f), {.2f, 1.3f, -.4f}}, hand_before{about({.8f, 0, .6f}, 1.7f), {.15f, 1.33f, -.35f}};
    const auto went = core::WayOfHand(eye, eye_before, hand, hand_before);
    const core::Vec3 on_it{.03f, -.05f, .08f};
    const auto seen = [&](const core::Pose& from, const core::Pose& at) { return core::Rotate(core::Conjugate(eye.orientation), at.position + core::Rotate(at.orientation, on_it) - from.position); };
    const auto grip = core::Rotate(core::Conjugate(eye.orientation), hand.position - eye.position), arm = seen(eye, hand) - grip;
    const float angle = core::Length(went.turn);
    const auto then = grip + went.way + core::Rotate(about(went.turn * (1 / angle), angle), arm);
    Check(core::Length(then - seen(eye_before, hand_before)) < 1e-5f, "what is on a hand goes the hand's way, turn and all");
    Check(angle < 3.1416f, "by the shorter turn");
    const auto tip = core::Rotate(core::Conjugate(eye.orientation), hand.position + core::Rotate(hand.orientation, {0, -1, 0}) - eye.position) - grip;
    Check(core::Length(went.fingers - tip) < 1e-5f, "and its fingers point where they do for the newest eye");
    const auto still = core::WayOfHand(eye, eye, hand, hand);
    Check(core::Length(still.way) < 1e-6f && core::Length(still.turn) < 1e-3f, "and a hand that rests goes nowhere");
}

// Where his chest is while he looks about, and a hand that nobody sees.
void BodyUnderTheEyes() {
    const core::Vec3 from_eyes{0, -.085f, .107f};
    const auto under = [&](const core::Quat& look, const core::Grips& grips, std::optional<core::Quat> drawn = {}) {
        // The head turns about the neck, which stands.
        const auto middle = core::Vec3{0, 1.6f, 0} - core::Rotate(look, from_eyes), side = core::Rotate(look, {.03f, 0, 0});
        const auto turned = drawn.value_or(look);
        return core::BodyUnder({turned, middle - side}, {turned, middle + side}, look, grips, from_eyes, .165f);
    };
    const auto level = under({}, {{core::Pose{{}, {-.2f, 1.3f, -.4f}}, {}}}), down = under({-std::sin(.4f), 0, 0, std::cos(.4f)}, {}), aside = under({0, std::sin(.4f), 0, std::cos(.4f)}, {});
    Check(core::Length(level.neck - core::Vec3{0, 1.6f, 0}) < 1e-5f && core::Length(level.chest - core::Vec3{0, 1.435f, 0}) < 1e-5f, "the chest hangs from the neck");
    Check(core::Length(down.chest - level.chest) < 1e-5f && core::Length(aside.chest - level.chest) < 1e-5f, "and stays there while he looks down or aside");
    const auto ahead = under({}, {}, core::Quat{0, std::sin(.04f), 0, std::cos(.04f)});
    Check(core::Length(ahead.neck - level.neck) < 1e-5f, "nor does a picture whose look was turned ahead, to where he will look by then, take the neck along");
    Check(core::Length(level.hands[0] - core::Vec3{-.2f, 1.3f, -.4f}) < 1e-6f, "a hand is where the controller is");
    Check(core::Length(level.hands[1] - core::Vec3{.25f, .885f, 0}) < 1e-5f && core::Length(down.hands[1] - level.hands[1]) < 1e-5f, "one that nobody sees hangs at his side");
}

}  // namespace

int main() {
    Heads();
    WayOfTheHead();
    HandThatTurns();
    BodyUnderTheEyes();
    RockBeside();
    ThirdRate();
    EconomyAt80();
    std::printf(g_failures ? "made frame: %d checks failed\n" : "made frame: all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
