// Where the hands are, in the heading of the neutral headset: yaw centers them, gravity stays up, and a loss is counted.
#include "core/grip_sample.h"
#include "core/head_sample.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "grip sample: %s\n", why);
    std::exit(1);
}

bool Near(const std::optional<core::Pose>& value, core::Vec3 expected) {
    return value && core::Length(value->position - expected) < 0.00001f;
}

core::Pose At(float x, float y, float z) { return {{}, {x, y, z}}; }

void Centered() {
    core::GripCenter center;
    const core::Quat yaw{0, 0.70710678f, 0, 0.70710678f}, pitch{0.25881905f, 0, 0, 0.96592583f};
    const auto look = core::Multiply(yaw, pitch);
    const core::EyePair eyes{{look, {1, 2, 2.97f}}, {look, {1, 2, 3.03f}}};
    const std::array<std::optional<core::Pose>, 2> grips{core::Pose{look, {0.65f, 1.7f, 3.2f}}, core::Pose{yaw, {0.8f, 2.1f, 2.8f}}};
    Check(!center.Sample(10, false, eyes, 0, grips).grips[0], "unfocused poses are lost");
    const auto first = center.Sample(20, true, eyes, 0, grips);
    Check(Near(first.grips[0], {-0.2f, -0.3f, -0.35f}) && Near(first.grips[1], {0.2f, 0.1f, -0.2f}),
          "yaw centers the grips in metres and leaves gravity up despite headset pitch");
    const auto turned = [](core::Quat q, core::Vec3 v) { return core::Rotate(q, v); };
    Check(core::Length(turned(first.grips[1]->orientation, {1, 2, 3}) - core::Vec3{1, 2, 3}) < 0.0001f &&
          core::Length(turned(first.grips[0]->orientation, {0, 0, -1}) - turned(pitch, {0, 0, -1})) < 0.0001f,
          "a hand that points with the neutral headset has no turn of its own, and its pitch remains");
    auto one = grips;
    one[0]->position.x = std::numeric_limits<float>::infinity();
    const auto invalid = center.Sample(35, true, eyes, 0, one);
    Check(!invalid.grips[0] && invalid.losses[0] > first.losses[0] && Near(invalid.grips[1], {0.2f, 0.1f, -0.2f}),
          "a nonfinite grip neutralizes only its own hand");
    const core::EyePair moved{{look, {1.5f, 2.2f, 2.97f}}, {look, {1.5f, 2.2f, 3.03f}}};
    const auto steady = center.Sample(45, true, moved, 0, grips);
    Check(Near(steady.grips[0], first.grips[0]->position), "moving the headset keeps the original neutral basis");
    const auto lost = center.Sample(50, false, moved, 0, grips);
    const auto back = center.Sample(1050, true, moved, 0, grips);
    Check(!lost.grips[0] && lost.losses[0] > steady.losses[0] && Near(back.grips[0], first.grips[0]->position),
          "a head that is lost takes the hands with it, and after a hitch they are where they were");
    const auto recentered = center.Sample(1055, true, moved, 1, grips);
    Check(recentered.losses[1] > first.losses[1] && Near(recentered.grips[1], {0.2f, -0.1f, -0.7f}),
          "a reference-space change marks both hands lost and resets the basis");
    const auto again = center.Sample(1055 + core::kHeadsetAwayMs, true, eyes, 1, grips);
    Check(Near(again.grips[0], first.grips[0]->position), "as does putting the headset on again");
}

void RecenterLookingStraightDown() {
    core::HeadCenter head;
    core::GripCenter hands;
    constexpr core::Quat yaw{0, .70710678f, 0, .70710678f};
    constexpr core::Quat pitch{-.70710678f, 0, 0, .70710678f};
    const auto down = core::Multiply(yaw, pitch);
    const core::EyePair eyes{{down, {1, 1.2f, 2.97f}}, {down, {1, 1.2f, 3.03f}}};
    const std::array<std::optional<core::Pose>, 2> grips{At(.65f, .9f, 3.2f), At(.8f, 1, 2.8f)};
    auto sample = head.Sample(10, true, eyes, 1);
    auto held = hands.Sample(10, true, eyes, 1, grips);
    Check(sample.rotation && sample.position && core::Length(*sample.position) < 1e-5f &&
          core::Length(core::Rotate(*sample.rotation, {1, 0, 0}) - core::Vec3{1, 0, 0}) < 1e-5f,
          "a recenter looking down keeps pitch and takes the head's heading from its right axis");
    Check(Near(held.grips[0], {-.2f, -.3f, -.35f}) && Near(held.grips[1], {.2f, -.2f, -.2f}),
          "the grips have the same neutral axes and retain tracking while looking straight down");
    sample = head.Sample(20, true, eyes, 2);
    held = hands.Sample(20, true, eyes, 2, grips);
    Check(sample.position && core::Length(*sample.position) < 1e-5f &&
          Near(held.grips[0], {-.2f, -.3f, -.35f}) && head.centred() == 2,
          "repeating the recenter at the same pose does not accumulate an offset");
}

}  // namespace

int main() {
    Centered();
    RecenterLookingStraightDown();
}
