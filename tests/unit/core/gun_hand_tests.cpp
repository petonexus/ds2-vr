#include "core/gun_hand.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "gun hand: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    using namespace core;
    Check(GunFollowsHand(5000, 5000, true), "a hand felt this very moment is where the gun is");
    Check(GunFollowsHand(5000 + kGunHandFreshMs, 5000, true), "and it still is at the edge of the time");
    Check(!GunFollowsHand(5001 + kGunHandFreshMs, 5000, true), "a hand last felt long ago is not: the arms stopped");
    Check(!GunFollowsHand(5000, 5000, false), "a right hand that is lost leaves the game's aim");
    Check(GunFollowsHand(4990, 5000, true), "a clock a little behind the last feel is not a stale hand");
    constexpr float s = 0.70710678f;
    const Pose hand{{s, 0, 0, s}, {0.2f, 1.3f, -0.4f}};
    const Pose head{{}, {0, 1.6f, 0}};
    const auto sight = GunSight(head, hand);
    Check(sight.has_value(), "a level grip has a sight in front of the eyes");
    const auto ray = sight->position - hand.position;
    constexpr float rad = 0.017453293f;
    Check(std::abs(Length(ray) - 15) < 0.001f && std::abs(std::atan2(ray.x, -ray.z) / rad - 1.9f) < 0.5f &&
          std::abs(std::asin(ray.y / Length(ray)) / rad + 7.5f) < 0.6f, "follow the measured shot, below and right of the grip axis");
    const Pose glance{{0, 0.258819f, 0, 0.965926f}, {-0.4f, 1.7f, -0.1f}};
    const auto fixed = GunSight(glance, hand);
    Check(fixed && Length(fixed->position - sight->position) < 0.001f, "looking away cannot drag the sight with the head");
    const auto left = GunSight(head, {Multiply(glance.orientation, hand.orientation), hand.position});
    Check(left && Length(left->position - hand.position - Rotate(glance.orientation, ray)) < 0.001f, "a turn follows the hand");
    Check(!GunSight(head, {{-s, 0, 0, s}, hand.position}), "no marker behind the player");
    // A heavy machine gun lies along the thumb, which then points ahead and the knuckles down.
    Check(PointsAhead({0, -1, 0}) && PointsAhead({0, .1f, -.99f}) && !PointsAhead({0, 1, 0}) && !PointsAhead({0, .1f, .99f}),
          "a barrel goes out past the knuckles or past the thumb, never back");
    Check(!GunSight(head, {{0, 0, 0, 0}, hand.position}), "a missing rotation cannot aim");
    return 0;
}
