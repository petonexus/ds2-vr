// Where an arm is in the world, from the joints of the player's model and where his body stands.
#include <cmath>
#include <cstdio>

#include "ds2/drawn_body.h"
#include "ds2/limb_check.h"

int main() {
    int failures = 0;
    const auto check = [&](bool ok, const char* what) { std::printf("%s: %s\n", ok ? "ok" : "FAIL", what), failures += !ok; };
    // He stands 2.5 km out and faces west: his right is north.
    const decima::BodyFrame body{{-2500.5, -875.25, 134.5}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}};
    const float half = std::sqrt(.5f);
    const core::LimbPose joints{{{{.2, 0, 1.4}, {.25, .1, 1.1}, {.2, .35, 1.2}, {.2, .45, 1.2}}}, {{{}, {0, 0, half, half}, {}}}};
    const auto limb = core::Placed(joints, ds2::PlaceOf(body));
    const auto stands = [](const core::WorldPlace& at, double x, double y, double z) { return std::hypot(at[0] - x, at[1] - y, at[2] - z) < 1e-5; };
    check(stands(limb.joints[0], -2500.5, -875.05, 135.9), "the shoulder is at his right");
    check(stands(limb.joints[2], -2500.85, -875.05, 135.7) && stands(limb.joints[3], -2500.95, -875.05, 135.7), "the hand is held out before him, to the west");
    // The elbow's own first axis points ahead of him in the model, which is west.
    const auto axis = core::Rotate(limb.turns[1], {1, 0, 0}), still = core::Rotate(limb.turns[0], {1, 0, 0});
    check(core::Length(axis - core::Vec3{-1, 0, 0}) < 1e-5f && core::Length(still - core::Vec3{0, 1, 0}) < 1e-5f, "a joint turns with its own turn and with the body");
    check(!ds2::LimbsOf(5)[0], "a picture that nobody numbered has no arms");

    // A forearm half a metre before him that goes 6 cm aside while he goes 10 cm ahead. The game's motion says where the pixel was.
    render::BuildEye eye{{-1, .8f, -.9f, .9f}, {}, {0, 1, 0}, {0, 0, 1}, {-1, 0, 0}, {-2500, -875, 136}, .05f}, before = eye;
    before.position[0] += .1;
    core::LimbPose now{{{{-2500.5, -874.8, 135.6}, {-2500.5, -874.9, 135.9}, {-2500.5, -875.1, 136.1}, {-2500.5, -875.2, 136.15}}}, {}}, then = now;
    for (auto& joint : then.joints) joint[1] -= .06;
    const auto moves = core::Between(now, then, eye.position);
    // The middle of the forearm is straight ahead at .5 m, and was at -.06 m aside and .6 m ahead.
    const float x = 1 / 1.8f, y = .5f, x_before = (-.06f / .6f + 1) / 1.8f;
    ds2::LimbPoint point{eye, before, *moves, {x, y}, {1000, 1000}};
    const std::array<float, 2> motion{(x_before - x) / -.5f, 0};
    const auto right = ds2::MissOf(point, .1f, motion);
    check(right && *right < .05f, "the known move lands where the game's motion leads");
    const auto wrong = ds2::MissOf(point, .1f, {});
    check(wrong && std::abs(*wrong - 55.6f) < .5f, "a move that is wrong is off by its way in pixels");
    check(!ds2::MissOf(point, .01f, motion), "the ground behind the arm is not the arm");
    std::printf(failures ? "limb poses: %d checks failed\n" : "limb poses: all passed\n", failures);
    return failures ? 1 : 0;
}
