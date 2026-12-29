// A jump that lands and a climb onto an edge fold the game's body. The eyes stay up, and a crouch that he asks for lowers them.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <optional>

#include "ds2/steady_camera.h"

namespace {

using enum ds2::CameraPosture;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "landing: %s\n", why);
    std::exit(1);
}

constexpr double kFrame = 1 / 60., kStands = 1.72;

struct Player {
    ds2::SteadyCamera steady;
    double now = 10, root = 5, seen = 0;  // `seen` is how high the eyes are over the root

    // One frame with the game's eyes `native` over the root, and so far ahead of it.
    double Step(ds2::CameraPosture posture, double native, bool crouches = false, double ahead = 0, bool stays_low = false) {
        decima::ViewFrustum camera{};
        camera.position = {0, ahead, root + native};
        camera.axis_forward = {0, 1, 0};
        camera.axis_right = {1, 0, 0};
        camera.axis_up = {0, 0, 1};
        const decima::BodyFrame body{{0, 0, root}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        now += kFrame;
        return seen = steady.Follow(camera, body, {}, 0, true, now, 7, posture, 0, 0, crouches, stays_low).position[2] - root;
    }
    void Walk(double seconds, double native = kStands) {
        for (double t = 0; t < seconds; t += kFrame) Step(OnFoot, native);
    }
};

// Crouch quickly, hold and rise again more slowly.
double Folds(double t, double low) {
    return t < .3 ? std::lerp(kStands, low, t / .3) : t < 1.3 ? low : std::min(kStands, std::lerp(low, kStands, (t - 1.3) / .7));
}

void ALandingKeepsTheEyesUp() {
    for (const double low : {.9, 1.1, 1.3}) {
        Player p;
        p.Walk(2);
        const double stood = p.seen;
        for (double t = 0; t < .9; t += kFrame) {
            p.root = 5 + 3 * t * (.9 - t);
            Check(std::abs(p.Step(Jump, 1.6) - stood) < .02, "the flight keeps them where they were");
        }
        Check(!p.steady.folded(), "a body that flies upright is not in the way");
        p.root = 5;
        bool folded = false;
        for (double t = 0; t < 2.6; t += kFrame) {
            Check(std::abs(p.Step(t < .1 ? Unspecified : t < .7 ? Lands : OnFoot, Folds(t, low)) - stood) < .03, "and so does the landing, with a stumble in it");
            folded = folded || p.steady.folded();
            Check(t > 2.1 || p.steady.folded() == folded, "a body that folded stays away until it stands");
        }
        Check(folded && !p.steady.folded() && !p.steady.holds_act(), "the trunk goes for that moment alone");
    }
}

void HisOwnCrouchGoesDown() {
    Player p;
    p.Walk(2);
    const double stood = p.seen;
    for (double t = 0; t < .9; t += kFrame) p.Step(Jump, 1.6);
    for (double t = 0; t < .5; t += kFrame) p.Step(OnFoot, Folds(t, 1.0));
    for (double t = 0; t < 1.2; t += kFrame) p.Step(OnFoot, 1.0, true);
    Check(p.seen < stood - .5 && !p.steady.folded(), "a crouch that he asks for after a landing lowers the view");
    Player low;
    low.Walk(2);
    low.Walk(2, 1.0);
    const double crouched = low.seen;
    for (double t = 0; t < .6; t += kFrame) low.Step(Jump, 1.0);
    low.Walk(.5, 1.0);
    Check(std::abs(low.seen - crouched) < .05 && !low.steady.folded(), "and a jump out of a crouch raises nothing");
    Player stays;
    stays.Walk(2);
    for (double t = 0; t < .9; t += kFrame) stays.Step(Jump, 1.6);
    stays.Walk(5, 1.0);
    Check(stays.seen < stood - .5 && !stays.steady.holds_act(), "a body that never stands up has the view after a while");
}

void ABreathThatIsHeldKeepsThemDown() {
    Player p;
    p.Walk(2);
    const double stood = p.seen;
    for (double t = 0; t < 2; t += kFrame) p.Step(OnFoot, 1.2, false, 0, true);
    for (double t = 0; t < 2; t += kFrame) Check(p.Step(OnFoot, 1.5, false, 0, true) < stood - .48, "a creep with the breath held stays down");
    for (double t = 0; t < 2; t += kFrame) p.Step(Rest, kStands, false, 0, true);
    Check(p.seen > stood - .05, "the word is for a walk alone");
}

void AClimbGoesUpWithoutADip() {
    Player p;
    p.Walk(2);
    const double stood = p.seen;
    double before = p.root + p.seen;
    for (double t = 0; t < 1.6; t += kFrame) {
        p.root = 5 + 1.2 * std::clamp((t - .3) / .9, 0., 1.);
        p.Step(StepUp, t < .2 ? 1.6 : .8, false, t > .6 && t < .9 ? 1.5 : 0);  // the game's camera leaves the body on the way
        Check(p.steady.folded(), "his trunk is away as he pulls himself up");
        Check(p.root + p.seen > before - .01 && p.root + p.seen - before < .06, "the view goes up and never down");
        before = p.root + p.seen;
    }
    for (double t = 0; t < 2; t += kFrame) Check(std::abs(p.Step(OnFoot, Folds(t + .8, .8)) - stood) < .25, "and stands on top");
    Check(std::abs(p.seen - stood) < .02 && !p.steady.folded(), "at the height that it had");
}

void ARideEndsIt() {
    Player p;
    p.Walk(2);
    for (double t = 0; t < .5; t += kFrame) p.Step(Jump, 1.2);
    Check(p.steady.folded(), "knees that come up in the flight are out of sight");
    p.Step(Ladder, 1.5);
    Check(!p.steady.folded() && !p.steady.holds_act(), "a ladder is no landing");
}

}  // namespace

int main() {
    ALandingKeepsTheEyesUp();
    HisOwnCrouchGoesDown();
    ABreathThatIsHeldKeepsThemDown();
    AClimbGoesUpWithoutADip();
    ARideEndsIt();
}
