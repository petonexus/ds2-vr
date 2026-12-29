#include "ds2/foot_eyes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "ds2/player_fit.h"

namespace {
using namespace ds2;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "foot eyes: %s\n", why);
    std::exit(1);
}

decima::ViewFrustum At(double x, double z) {
    decima::ViewFrustum view{};
    view.position = {x, 5, z};
    return view;
}

void OnFootTheViewStandsAtTheGamesHeight() {
    const auto placed = At(1, 11.72);
    for (const auto posture : {CameraPosture::OnFoot, CameraPosture::Jump, CameraPosture::Rest, CameraPosture::Unspecified}) {
        FootEyes lower;
        Check(lower.Lower(placed, true, posture, std::nullopt, 1).position == placed.position,
              "on foot the view stands where the animation's eyes stand, 1.72 m over the ground");
        FootEyes tall;
        const auto view = tall.Lower(At(1, 11.80), true, posture, 180, 1);
        Check(std::abs(view.position[2] - 11.72) < 1e-9 && view.position[0] == 1 && view.position[1] == 5, "and a taller stance comes down to it");
    }
}

void VehiclesAndAnUnplacedViewKeepTheirHeight() {
    const auto native = At(1, 11.6), placed = At(1.5, 11.72);
    for (const auto posture : {CameraPosture::Truck, CameraPosture::Rider, CameraPosture::Board}) {
        FootEyes lower;
        Check(lower.Lower(placed, true, posture, std::nullopt, 1).position == placed.position, "riding keeps the height it has");
    }
    FootEyes lower;
    Check(lower.Lower(native, false, CameraPosture::OnFoot, std::nullopt, 1).position == native.position,
          "a camera that Follow did not place, as when it is not over the body, keeps its place");
}

// S044 / 005: after a second of standing still the view settled 1.79 m over the root, and a camera's own standing
// height reaches 1.85. The view must come to the same 1.72 m, and not dip under it on the way.
void WhateverTheCamerasStandingHeightTheViewComesTo172() {
    for (const double standing : {1.72, 1.744, 1.790, 1.816}) {
        SteadyCamera steady;
        FootEyes lower;
        const decima::BodyFrame body{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        double at = 1, lowest = 9, last = 0;
        for (int i = 0; i < 150; ++i) {
            auto native = At(0, standing);
            native.position[1] = 0;
            native.axis_forward = {0, 1, 0};
            native.axis_right = {1, 0, 0};
            native.axis_up = {0, 0, 1};
            const auto placed = steady.Follow(native, body, {}, 0, true, at += 0.03, 7, CameraPosture::OnFoot);
            if (i == 0 && standing == 1.72)
                Check(placed.position == native.position && steady.placed(), "centering a view already over the root still places it");
            last = lower.Lower(placed, steady.placed(), CameraPosture::OnFoot, LastHeight(at).standing_cm, at).position[2];
            lowest = std::min(lowest, last);
        }
        Check(std::abs(last - 1.72) < .01, "standing still, the view is at 1.72 m whatever the animation's eyes");
        Check(lowest > 1.71, "and it did not dip under it while the standing height was being measured");
        Check(std::abs(*LastHeight(at).standing_cm / 100. - FootEyesDrop(LastHeight(at).standing_cm) - 1.72) < .001 && FootEyesDrop(std::nullopt) == 0,
              "the panel counts the same drop");
    }
}

void AGapPreservesThePartialStandingDrop() {
    SteadyCamera steady;
    FootEyes lower;
    const decima::BodyFrame body{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    auto native = At(0, 1.85);
    native.position[1] = 0;
    native.axis_forward = {0, 1, 0};
    native.axis_right = {1, 0, 0};
    native.axis_up = {0, 0, 1};
    const auto follow = [&](double at) {
        const auto view = steady.Follow(native, body, {}, 0, true, at, 7, CameraPosture::OnFoot);
        return lower.Lower(view, steady.placed(), CameraPosture::OnFoot, LastHeight(at).standing_cm, at).position[2];
    };
    double at = 1, before = follow(at);
    while (!LastHeight(at).standing_cm && at < 4) before = follow(at += .02);
    Check(LastHeight(at).standing_cm == 185, "the quiet sample is tall enough to exercise the new drop");
    const auto after = follow(at += .3);
    Check(std::abs(after - before) < .01, "a tracking gap during the standing blend does not drop the eyes");
    double resumed = after;
    for (int i = 0; i < 40; ++i) resumed = follow(at += .02);
    Check(std::abs(resumed - 1.72) < .01, "the eyes resume blending when tracking continues");
}

// Migrating a saved camera height should keep the eyes at the same height above the ground.
void TheHeightHeChoseStaysWhereItIs() {
    const auto fit = core::Fit::FromJson(R"({"version": 3, "camera_height_cm": 20})");
    Check(fit.has_value(), "read the saved camera height");
    SetPlayerFit(*fit);
    struct View {
        SteadyCamera steady;
        FootEyes lower;
        double last = 0;
    } tall, plain;  // the second is the same game without the taller body
    const decima::BodyFrame body{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    double at = 1;
    // The game's camera rides on a head that the taller body holds 19 cm higher, and later sinks into the crouch of the stick.
    const auto run = [&](double native, float raised, int frames) {
        for (int i = 0; i < frames; ++i) {
            at += .0138;
            for (auto* one : {&plain, &tall}) {
                const float part = one == &tall ? raised : 0;
                auto camera = At(0, native + part);
                camera.position[1] = 0;
                camera.axis_forward = {0, 1, 0};
                camera.axis_right = {1, 0, 0};
                camera.axis_up = {0, 0, 1};
                const auto view = one->steady.Follow(camera, body, {}, 0, true, at, 7, CameraPosture::OnFoot, 0, part);
                one->last = one->lower.Lower(view, one->steady.placed(), CameraPosture::OnFoot, LastHeight(at).standing_cm, at).position[2];
            }
            Check(std::abs(tall.last - plain.last) < 1e-5 && tall.steady.crouched(at) == plain.steady.crouched(at),
                  "in every frame the view is the one of the game's own body");
        }
    };
    const auto& last = tall.last;
    auto& steady = tall.steady;
    run(1.72, .19f, 200);
    Check(std::abs(last - 1.80) < .01, "standing, his eyes stay 1.80 m over the ground");
    Check(steady.crouched(at) == false, "and he stands");
    run(1.35, .30f, 200);
    Check(std::abs(last - 1.44) < .015 && steady.crouched(at) == true, "a crouch of the stick takes them down with the game's own");
    run(1.72, .19f, 200);
    Check(std::abs(last - 1.80) < .01, "and up again");
    // A menu, a ride or a rope ends the pose, and with it the part that the camera is given back.
    double low = 9, high = 0;
    for (const float raised : {0.f, .19f, 0.f}) {
        for (int i = 0; i < 40; ++i) {
            run(1.72, raised, 1);
            low = std::min(low, last);
            high = std::max(high, last);
        }
    }
    Check(high - low < .005, "the view does not move when the taller body comes and goes");
    SetPlayerFit(core::Fit{});
}

}  // namespace

int main() {
    TheHeightHeChoseStaysWhereItIs();
    OnFootTheViewStandsAtTheGamesHeight();
    VehiclesAndAnUnplacedViewKeepTheirHeight();
    WhateverTheCamerasStandingHeightTheViewComesTo172();
    AGapPreservesThePartialStandingDrop();
}
