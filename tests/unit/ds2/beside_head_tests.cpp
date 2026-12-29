#include "ds2/beside_head.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "beside head: %s\n", why);
    std::exit(1);
}

core::Quat About(core::Vec3 axis, float degrees) {
    const float half = degrees * std::numbers::pi_v<float> / 360;
    return {axis.x * std::sin(half), axis.y * std::sin(half), axis.z * std::sin(half), std::cos(half)};
}

const auto kFour = decima::ShoulderBox(68).value();
const core::Quat kLevel = About({1, 0, 0}, 90);  // the barrel straight ahead

// The right eye in the axes of the gun, once it has gone aside.
core::Vec3 RightEye(const core::Pose& grip, const core::Pose& head) {
    const auto gun = grip.position + ds2::BesideHead(kFour, grip, head);
    return decima::InGun(core::Rotate(core::Conjugate(grip.orientation), head.position + core::Rotate(head.orientation, {.032f, 0, 0}) - gun));
}

void PassesTheCheek() {
    // Run S087, trial 003: the hand 8 cm right of the middle, 36 cm below the eyes and 10 cm ahead of them.
    const core::Pose head{About({1, 0, 0}, -20), {}}, grip{kLevel, {.08f, -.36f, -.10f}};
    const auto way = ds2::BesideHead(kFour, grip, head);
    Check(way.x > .14f && way.x < .17f && std::abs(way.y) < .001f && std::abs(way.z) < .001f, "it slides to the right by a hand's width");
    const auto eye = RightEye(grip, head);
    Check(eye.x < kFour.low.x - .069f, "and clears the right eye");
    Check(eye.x > -.22f && eye.x < -.10f, "with its sight, which hangs on its left side, before that eye");
    // Nothing of the side wall that the view holds, 54 degrees to the side, is nearer than where the picture begins.
    Check((kFour.low.x - eye.x) / std::tan(54.f * std::numbers::pi_v<float> / 180) > .05f, "so no tube is cut open");
    Check(ds2::BesideHead(kFour, {kLevel, {.24f, -.20f, -.10f}}, {}).x < .01f, "a hand beside the shoulder keeps it where it is");
    Check(core::Length(ds2::BesideHead(kFour, {kLevel, {.10f, -.75f, -.25f}}, {})) == 0, "and so does one at the hip");
    Check(core::Length(ds2::BesideHead(kFour, {kLevel, {.10f, -.30f, -.90f}}, {})) == 0, "or one held far out");
}

void FollowsTheHandWithoutAJump() {
    for (int row = 0; row < 3; ++row) {
        core::Vec3 before{};
        for (int i = 0; i <= 120; ++i) {
            const float at = -.9f + .015f * i;
            core::Vec3 hand{.08f, -.25f, -.10f};
            (row == 0 ? hand.x : row == 1 ? hand.y : hand.z) = at;
            const auto now = ds2::BesideHead(kFour, {kLevel, hand}, {});
            Check(i == 0 || core::Length(now - before) < .035f, "a hand that moves by 1.5 cm never throws the gun aside");
            Check(core::Length(now) <= .3001f, "nor out of the hand");
            before = now;
        }
    }
    // Turned to the side, the way is still the gun's own right.
    const auto turned = core::Multiply(About({0, 1, 0}, -40), kLevel);
    const auto way = ds2::BesideHead(kFour, {turned, {.05f, -.30f, -.05f}}, {});
    const auto along = core::Rotate(turned, {0, -1, 0});
    Check(core::Length(way) > .05f && std::abs(core::Dot(way, along)) < .001f, "it never slides along its barrel");
}

void OnlyTheFourTubes() {
    for (const auto id : {68, 69, 72, 73}) Check(decima::ShoulderBox(static_cast<std::uint16_t>(id)).has_value(), "the launcher with four tubes");
    // The others are narrow and have the sight on top, so the eye belongs behind them.
    for (const auto id : {19, 24, 60, 65, 70, 71, 75, 140}) Check(!decima::ShoulderBox(static_cast<std::uint16_t>(id)), "and no other gun");
}

}  // namespace

int main() {
    PassesTheCheek();
    FollowsTheHandWithoutAJump();
    OnlyTheFourTubes();
}
