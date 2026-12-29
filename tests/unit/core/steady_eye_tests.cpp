#include "core/steady_eye.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <utility>

namespace {

using core::SteadyEye;

void Require(bool condition, const char* message) {
    if (condition) return;
    std::cerr << "[FAIL] " << message << '\n';
    std::exit(1);
}

constexpr double kTau = 6.283185307;
double Bob(double t) { return 1.62 + 0.05 * std::sin(kTau * 2.2 * t); }  // the head of a walk, lower than at rest

void AWalkDoesNotBob(double fps) {
    SteadyEye eye;
    const double dt = 1 / fps;
    eye.Follow(40, 41.73, dt);
    for (double t = 0; t < 10; t += dt) {
        const double view = eye.Follow(40, 40 + Bob(t), dt);
        Require(std::abs(view - 41.72) < 1e-6, "the view stays at one height while the head of the animation bobs");
    }
}

void ASlopeIsFollowedWithoutDelay() {
    SteadyEye eye;
    const double dt = 1.0 / 30;
    double ground = 0;
    for (double t = 0; t < 4; t += dt) {
        ground = -0.8 * t;
        const double off = eye.Follow(ground, ground + Bob(t), dt) - ground - 1.72;
        Require(std::abs(off) < 0.12, "the start of a slope moves the view off by less than 12 cm");
        Require(t < 1.5 || std::abs(off) < 0.005, "a slope in progress is followed without delay");
    }
}

void AStepIsSpreadOverSomeFrames(double fps) {
    SteadyEye eye;
    const double dt = 1 / fps;
    double last = eye.Follow(0, 1.72, dt);
    for (double t = 0; t < 2; t += dt) {
        const double view = eye.Follow(0.18, 1.9, dt);
        Require(view - last < 1.9 * dt + 1e-6, "a step lifts the view at less than 1.9 m a second");
        Require(view - 0.18 > 1.5 && view - 0.18 < 1.75, "the view never sinks toward the ground, nor flies off");
        Require(t < 1.2 || std::abs(view - 1.9) < 0.005, "the view is on the step after a second");
        last = view;
    }
}

void AFallStaysWithTheBody() {
    SteadyEye eye;
    const double dt = 1.0 / 30;
    eye.Follow(0, 1.72, dt);
    for (double t = 0; t < 1.5; t += dt) {
        const double ground = -4.9 * std::min(t, 0.6) * std::min(t, 0.6);  // then it lands
        const double over = eye.Follow(ground, ground + 1.72, dt) - ground;
        Require(over > 1.51 && over < 1.93, "a fall and its end keep the view within 20 cm of the head");
    }
}

void ACrouchIsFollowed() {
    SteadyEye eye;
    const double dt = 1.0 / 30;
    double last = eye.Follow(0, 1.72, dt);
    const auto run = [&](double from, double to, double seconds, double bob) {
        for (double t = 0; t < seconds; t += dt) {
            const double height = from + (to - from) * std::min(1.0, t / 0.5) + bob * std::sin(kTau * 2 * t);
            const double view = eye.Follow(0, height, dt);
            Require((to - from) * (view - last) > -1e-4, "the view goes to another posture without turning back");
            last = view;
        }
    };
    run(1.72, 1.1, 2.5, 0);
    Require(std::abs(last - 1.1) < 0.03, "a crouch lowers the view as far as the body");
    const double crouched = last;
    run(1.1, 1.1, 3, 0.05);
    Require(std::abs(last - crouched) < 0.005, "a crouched walk does not bob");
    run(1.1, 1.72, 2.5, 0);
    Require(std::abs(last - 1.72) < 0.005, "getting up ends at the height of standing");
}

// The animation's eyes: standing, then lowered by `drop` over half a second from `at`, and up again from `back`.
double Animation(double t, double drop, double at, double back) {
    return 1.72 - drop * (std::clamp((t - at) / 0.5, 0.0, 1.0) - std::clamp((t - back) / 0.5, 0.0, 1.0));
}

void StandingAfterACrouchDoesNotOvershoot() {
    SteadyEye eye;
    eye.Follow(0, 1.28, 0.03);
    for (int i = 0; i < 100; ++i)
        Require(eye.Follow(0, 1.82, 0.03) <= SteadyEye::kStanding + 0.005, "rising to a tall standing pose does not rebound");
}

void AHeadDownInTheRoomIsNotLoweredTwice() {
    SteadyEye eye;
    const double dt = 1.0 / 30;
    Require(!eye.crouched(), "nothing is known before the first frame");
    eye.Follow(0, 1.72, dt);
    Require(eye.crouched() == std::optional(false), "a standing player is not crouched");
    double t = 0;
    for (; t < 3; t += dt) {
        Require(std::abs(eye.Follow(0, Animation(t, 0.52, 0.2, 99), dt, true) - 1.72) < 1e-6,
                "the view stays at standing while the head is down, whatever the game does");
    }
    Require(eye.crouched() == std::optional(true), "and the game's crouch is seen all the same");
    double lowest = 9, highest = 0, view = 0;
    for (t = 0; t < 4; t += dt) {  // the head comes up, and the game stands a little later
        view = eye.Follow(0, Animation(t, 0.52, -9, 0.3), dt, false);
        lowest = std::min(lowest, view);
        highest = std::max(highest, view);
    }
    Require(lowest > 1.72 - 0.02 && highest < 1.72 + 0.02, "the view stays up while the game gets up, and does not dip as it hands over");
    Require(std::abs(view - 1.72) < 0.005 && eye.crouched() == std::optional(false), "and ends at standing");
}

void AGameThatDoesNotStandLetsTheViewDownGently() {
    SteadyEye eye;
    const double dt = 1.0 / 30;
    eye.Follow(0, 1.72, dt);
    double t = 0, view = 1.72, last = 1.72, biggest = 0;
    for (; t < 3; t += dt) eye.Follow(0, Animation(t, 0.52, 0, 99), dt, true);
    for (t = 0; t < 2.9; t += dt) {
        Require(std::abs(eye.Follow(0, 1.2, dt, false) - 1.72) < 1e-6, "a head that is up keeps the view at standing for about three seconds");
    }
    for (t = 0; t < 3; t += dt) {
        view = eye.Follow(0, 1.2, dt, false);
        biggest = std::max(biggest, last - view);
        last = view;
    }
    Require(biggest < 0.12 && std::abs(view - 1.2) < 0.02, "and then lowers it to the game's crouch in a few frames, not in one");
}

void ACrouchOfTheStickAloneStillLowersTheView() {
    SteadyEye eye;
    const double dt = 1.0 / 30;
    eye.Follow(0, 1.72, dt);
    double view = 0;
    for (double t = 0; t < 3; t += dt) view = eye.Follow(0, Animation(t, 0.52, 0, 99), dt, false);
    Require(std::abs(view - 1.2) < 0.03 && eye.crouched() == std::optional(true), "with the head up the view goes down with the animation");
}

// The breath held: 1.2 m at rest, and a creep whose head comes to 1.5 m, 22 cm under standing.
void ACreepWithTheBreathHeldStaysDown() {
    const double dt = 1.0 / 60;
    const auto walk = [&](SteadyEye& eye, double height, double seconds, bool low) {
        double lowest = 9, highest = 0;
        for (double t = 0; t < seconds; t += dt) {
            const double view = eye.Follow(0, height + .03 * std::sin(kTau * 2 * t), dt, false, false, SteadyEye::Motion::Ordinary, low);
            lowest = std::min(lowest, view), highest = std::max(highest, view);
        }
        return std::pair{lowest, highest};
    };
    for (const bool low : {false, true}) {
        SteadyEye eye;
        walk(eye, 1.72, 1, false);
        walk(eye, 1.2, 3, low);
        Require(eye.crouched() == std::optional(true), "he goes down by himself");
        const auto [lowest, highest] = walk(eye, 1.5, 4, low);
        if (low) Require(highest < 1.23 && highest - lowest < .03 && eye.crouched() == std::optional(true), "and the view stays there as he creeps");
        else Require(highest > 1.7 && eye.crouched() == std::optional(false), "without the game's word it goes up to standing, over bent legs");
        walk(eye, 1.72, 2.5, false);
        Require(std::abs(eye.Follow(0, 1.72, dt) - 1.72) < .005 && eye.crouched() == std::optional(false), "the breath let go, he stands");
    }
    SteadyEye walks;
    walk(walks, 1.72, 1, false);
    Require(walk(walks, 1.5, 2, true).first < 1.5, "one who never stops goes as low as his creep");
    walk(walks, 1.72, 2.5, false);
    Require(std::abs(walks.Follow(0, 1.72, dt) - 1.72) < .005, "and comes all the way up again");
}

void ACalibratedTallStanceCanCrouch() {
    SteadyEye eye;
    constexpr double dt = 1.0 / 30, standing = 1.85, crouched = 1.52;
    double view = 0;
    for (int i = 0; i < 120; ++i) view = eye.Follow(0, standing, dt, false, true);
    Require(std::abs(view - standing) < .002, "the tall standing height has been learned");
    for (int i = 0; i < 150; ++i) view = eye.Follow(0, crouched, dt);
    Require(eye.crouched() == std::optional(true), "33 cm below measured standing is a crouch");
    Require(std::abs(view - crouched) < .02, "the held standing eyes follow the crouch");
    eye.Reset();
    Require(std::abs(eye.Follow(10, 10 + crouched, dt) - 10 - crouched) < .01,
            "reacquiring the same player in a crouch does not jump up to standing");
    for (int i = 0; i < 150; ++i) view = eye.Follow(10, 10 + standing, dt);
    Require(std::abs(view - 10 - standing) < .01 && eye.crouched() == std::optional(false),
            "standing again returns to the learned height");
}

void AHeadThatGoesDownOverACrouchedGameRaisesTheViewGently() {
    SteadyEye eye;
    const double dt = 1.0 / 30;
    eye.Follow(0, 1.1, dt);
    double view = 0, last = 1.1, biggest = 0;
    for (double t = 0; t < 2; t += dt) last = view = eye.Follow(0, 1.1, dt, false);
    Require(std::abs(view - 1.1) < 1e-6, "a player crouched with the stick is seen low");
    for (double t = 0; t < 2; t += dt) {
        view = eye.Follow(0, 1.1, dt, true);
        biggest = std::max(biggest, view - last);
        last = view;
    }
    Require(biggest < 0.14 && std::abs(view - 1.72) < 0.005, "and a head that goes down lifts it to standing in a few frames, not in one");
}

void ALookThatStartsWithTheHeadDownIsAtStanding() {
    SteadyEye eye;
    Require(std::abs(eye.Follow(30, 31.2, 0.03, true) - 31.72) < 1e-9, "a head already down when the view begins has it at standing");
    eye.Reset();
    Require(!eye.crouched(), "and nothing is known after a reset");
}

void ReacquireDuringTheFirstStandingMeasurement() {
    for (const double dt : {1. / 30, 1. / 45, 1. / 90}) {
        SteadyEye eye;
        double level = 0;
        for (int i = 0; i < 180; ++i) {
            level = eye.Follow(0, 1.816, dt, false, true);
            if (level > SteadyEye::kStanding + .001) break;
        }
        Require(level > SteadyEye::kStanding && level < 1.78, "interrupt the first height measurement while it is settling");
        for (int n = 0; n < 2; ++n) {
            eye.Reset();
            const double start = eye.Follow(100, 101.816, .35, false, true) - 100;
            Require(std::abs(start - level) < .001, "reacquiring the walker cannot skip the rest of the standing adjustment");
            level = eye.Follow(100, 101.816, dt, false, true) - 100;
        }
        for (int frame = 0; frame < 110; ++frame) level = eye.Follow(100, 101.816, dt, false, true) - 100;
        Require(std::abs(level - 1.816) < .001, "the final reference is still the measured standing height");
        eye.Reset();
        Require(std::abs(eye.Follow(10, 11.21, dt) - 11.21) < .001, "a fresh crouch still starts down");
    }
}

void AnotherPlaceStartsAnew() {
    SteadyEye eye;
    eye.Follow(0, 1.72, 0.03);
    Require(std::abs(eye.Follow(30, 31.7, 0.03) - 31.72) < 1e-9, "a player put elsewhere is seen there at once");
    Require(std::abs(eye.Follow(30.5, 32.2, 0.6) - 32.22) < 1e-9, "so is one after a pause");
    eye.Reset();
    Require(std::abs(eye.Follow(30, 31.1, 0.03) - 31.1) < 1e-9, "one who starts crouched is seen crouched");
}

}  // namespace

int main() {
    for (const double fps : {30.0, 90.0}) {
        AWalkDoesNotBob(fps);
        AStepIsSpreadOverSomeFrames(fps);
    }
    ASlopeIsFollowedWithoutDelay();
    AFallStaysWithTheBody();
    ACrouchIsFollowed();
    StandingAfterACrouchDoesNotOvershoot();
    AHeadDownInTheRoomIsNotLoweredTwice();
    AGameThatDoesNotStandLetsTheViewDownGently();
    ACrouchOfTheStickAloneStillLowersTheView();
    ACreepWithTheBreathHeldStaysDown();
    ACalibratedTallStanceCanCrouch();
    AHeadThatGoesDownOverACrouchedGameRaisesTheViewGently();
    ALookThatStartsWithTheHeadDownIsAtStanding();
    AnotherPlaceStartsAnew();
    ReacquireDuringTheFirstStandingMeasurement();
}
