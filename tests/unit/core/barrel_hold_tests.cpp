// The left hand on the barrel of a long gun, where the player closed it.
#include "core/barrel_hold.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

using namespace core;

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "barrel hold: %s\n", why.c_str());
    std::exit(1);
}

Quat About(Vec3 axis, float degrees) {
    const float half = degrees * 3.14159265f / 360;
    return {axis.x * std::sin(half), axis.y * std::sin(half), axis.z * std::sin(half), std::cos(half)};
}
Vec3 Unit(Vec3 v) { return v * (1 / Length(v)); }

// Model 158 as the game showed it on 21 and 22 December 2026: its muzzle in the right hand, and its own left hand there.
const BarrelLine kBarrel{{.016f, -.6895f, -.0180f}, Unit({.0352f, -.9914f, .1263f})};
const Pose kPlace{{-.3489f, .5622f, .1668f, .7310f}, {-.0138f, -.3872f, -.0268f}};

Vec3 OnLine(float ahead) { return kBarrel.origin + kBarrel.forward * ((-ahead - kBarrel.origin.y) / kBarrel.forward.y); }
Vec3 Across(Vec3 v) { return v - kBarrel.forward * Dot(v, kBarrel.forward); }

struct Side {
    const char* name;
    Vec3 out;      // from the barrel to the hand
    Vec3 fingers;  // of a left arm that comes from behind and from the left
};
const Side kSides[]{{"above", {0, 0, -1}, Unit({.6f, -.8f, 0})}, {"left", {-1, 0, 0}, Unit({0, -.8f, -.6f})},
                    {"above left", Unit({-1, 0, -1}), Unit({.5f, -.7f, -.5f})}, {"right", {1, 0, 0}, Unit({0, -.8f, .6f})}};

// A left hand off the line by `far`, on a side, with its palm to the barrel.
Pose Hand(const Side& side, float ahead, float far) {
    const auto out = Unit(Across(side.out)), palm = out * -1;
    const auto fingers = Unit(side.fingers - palm * Dot(side.fingers, palm));
    return {FromAxes(palm, fingers * -1, Cross(palm, fingers * -1)), OnLine(ahead) + out * far};
}

void ThePalmLandsOnItsOwnSide() {
    const float radius = Length(Across(kPlace.position - kBarrel.origin));
    Check(radius > .03f && radius < .05f, "the tube is as thick as the game's own hold says");
    for (const auto& side : kSides) for (const float far : {.02f, .05f, .09f}) {
        const auto say = [&](const char* what) { return std::string(side.name) + " at " + std::to_string(far) + ": " + what; };
        const auto hand = Hand(side, .40f, far);
        const auto held = HoldBarrel(kBarrel, hand, kPlace);
        Check(held.has_value(), say("a hand on the barrel holds it"));
        const auto out = Unit(Across(side.out)), off = Across(held->hand.position - kBarrel.origin);
        Check(std::abs(Length(off) - radius) < .001f && Dot(Unit(off), out) > .999f, say("on the tube, on the side of the hand"));
        Check(std::abs(Dot(held->hand.position - hand.position, kBarrel.forward)) < .001f, say("no nearer and no farther along it"));
        Check(Dot(Rotate(held->hand.orientation, {1, 0, 0}), out) < -.999f, say("the palm on it"));
        const auto fingers = Rotate(held->hand.orientation, {0, -1, 0});
        Check(std::abs(Dot(fingers, kBarrel.forward)) < .65f, say("the fingers go round it, not along it"));
        Check(Dot(fingers, side.fingers) > .7f, say("turned no more than that asks for"));
        Check(std::abs(held->gap - std::abs(far - radius)) < .001f, say("and it tells how far the hand was"));
    }
}

void FingersAlongTheBarrelGoOverIt() {
    for (const float turn : {-4.f, 0.f, 4.f}) for (const auto& [side, way] : {std::pair{kSides[0], Vec3{1, 0, 0}}, {kSides[1], {0, 0, -1}}}) {
        auto straight = side;
        straight.fingers = Rotate(About(side.out, turn), {0, -1, 0});
        const auto held = HoldBarrel(kBarrel, Hand(straight, .40f, .04f), kPlace);
        Check(held && Dot(Rotate(held->hand.orientation, {0, -1, 0}), way) > .6f, std::string(side.name) + ": a hand along the barrel closes over it");
    }
    // Fingers that already cross it are left as they are.
    auto crossed = kSides[0];
    crossed.fingers = {1, 0, 0};
    const auto hand = Hand(crossed, .40f, .04f);
    const auto held = HoldBarrel(kBarrel, hand, kPlace);
    Check(held && Dot(Rotate(held->hand.orientation, {0, -1, 0}), Rotate(hand.orientation, {0, -1, 0})) > .999f, "a hand across it keeps its turn");
}

// The game's own hold, and the ways the maintainer closed on it in the session of 21 December.
void TheUsualHoldIsNotTheBarrels() {
    Check(!HoldBarrel(kBarrel, kPlace, kPlace), "the game's own place");
    for (const float roll : {-45.f, -20.f, 20.f, 45.f}) {
        const auto turned = Multiply(About(kBarrel.forward, roll), kPlace.orientation);
        for (const Vec3 off : {Vec3{}, Vec3{0, 0, -.08f}, Vec3{-.04f, .05f, -.04f}, Vec3{-.03f, 0, .02f}})
            Check(!HoldBarrel(kBarrel, {turned, kPlace.position + off}, kPlace), "with the palm up it is the game's, also for a hand over the barrel");
    }
    const auto general = SupportGrip({}, true);
    Check(!HoldBarrel(kBarrel, general, general), "nor before the game has shown its place");
    Check(HoldBarrel(kBarrel, Hand(kSides[0], .40f, .05f), general).has_value(), "but a hand from above holds it then as well");
}

void NothingElseIsTheBarrel() {
    const auto& above = kSides[0];
    const auto holds = [&](const Pose& hand) { return HoldBarrel(kBarrel, hand, kPlace).has_value(); };
    const float radius = Length(Across(kPlace.position - kBarrel.origin));
    for (const auto& side : kSides) {
        Check(holds(Hand(side, .40f, radius + .055f)), std::string(side.name) + ": 5.5 cm off the tube is on it");
        Check(!holds(Hand(side, .40f, radius + .065f)), std::string(side.name) + ": 6.5 cm off it is not");
    }
    Check(holds(Hand(above, .27f, .05f)) && !holds(Hand(above, .25f, .05f)), "the bolt and the magazine keep the receiver");
    Check(holds(Hand(above, .62f, .05f)) && !holds(Hand(above, .66f, .05f)) && !holds(Hand(above, .75f, .05f)), "nor ahead of the muzzle");
    auto away = Hand(above, .40f, .05f);
    away.orientation = Multiply(About(kBarrel.forward, 180), away.orientation);
    Check(!holds(away), "the back of a hand holds nothing");
    auto pointing = Hand(above, .40f, .05f);
    pointing.orientation = Multiply(About({1, 0, 0}, 80), pointing.orientation);
    Check(!holds(pointing), "nor a palm that looks along the barrel");
    const Pose under{FromAxes({0, 1, 0}, {-1, 0, 0}, {0, 0, 1}), {0, -.33f, -.5f}};  // right on a barrel that lies along the thumb
    Check(!HoldBarrel({{0, -.30f, -.9f}, {0, 0, -1}}, under, kPlace), "a heavy gun has its own places");
    Check(!HoldBarrel({kBarrel.origin, {}}, Hand(above, .40f, .05f), kPlace), "no barrel, no hold");
}

// A sight that stays on top of the gun: the hand from above never ends in it.
constexpr float kSight = .30f;
void AHandFromAboveClearsTheSight() {
    const auto held = [&](const Side& side, float ahead, float sight = kSight) { return HoldBarrel(kBarrel, Hand(side, ahead, .05f), kPlace, sight); };
    const auto& above = kSides[0];
    for (const float ahead : {.36f, .45f}) {
        const auto with = held(above, ahead), without = held(above, ahead, 0);
        Check(with && without && Length(with->hand.position - without->hand.position) < 1e-6f, "ahead of the sight it lies where it closed");
    }
    for (const float ahead : {.30f, .33f}) {
        const auto lies = held(above, ahead);
        Check(lies && std::abs(-lies->hand.position.y - .35f) < .002f, "a hand on its end goes just ahead of it");
        Check(std::abs(Length(Across(lies->hand.position - kBarrel.origin)) - Length(Across(kPlace.position - kBarrel.origin))) < .001f, "and stays on the barrel");
    }
    const auto over = held(above, .27f);
    Check(over && Length(over->hand.position - kPlace.position) < 1e-6f, "one in the middle of it goes to the game's place");
    const auto never = held(above, .62f, 1.f);
    Check(never && Length(never->hand.position - kPlace.position) < 1e-6f, "as on a gun that has one all the way");
    const auto left = held(kSides[1], .27f), bare = held(kSides[1], .27f, 0);
    Check(left && bare && Length(left->hand.position - bare->hand.position) < 1e-6f, "a hand from the left lies beside it as before");
}

// The hand from above on a gun that turns under the arm: the wrist changes sides once the arm does.
void TheWristFollowsTheArm() {
    const auto held = HoldBarrel(kBarrel, Hand(kSides[0], .40f, .04f), kPlace)->hand;
    const auto shoulder = [&](float right) { return held.position + Vec3{right, .45f, .05f}; };
    const auto comes = [&](float right, bool crossed) { return ComesAcross(kBarrel, held, shoulder(right), crossed); };
    Check(!comes(-.30f, false) && !comes(0, false), "an arm from the left leaves it");
    Check(comes(.25f, false), "one from the right takes it over");
    Check(comes(.03f, true) && !comes(.03f, false), "between the two it stays as it is");
    Check(!comes(-.10f, true), "and an arm from the left again takes it back");
    const auto over = CrossedOver(kBarrel, held);
    const auto way = [](const Pose& hand, Vec3 axis) { return Rotate(hand.orientation, axis); };
    Check(Length(over.position - held.position) < 1e-6f && Length(way(over, {1, 0, 0}) - way(held, {1, 0, 0})) < 1e-4f, "the palm lies as it did");
    Check(way(held, {0, -1, 0}).x > .6f && way(over, {0, -1, 0}).x < -.6f, "the fingers go over to the other side");
    Check(Length(way(CrossedOver(kBarrel, over), {0, -1, 0}) - way(held, {0, -1, 0})) < 1e-4f, "and back");
}

}  // namespace

int main() {
    TheWristFollowsTheArm();
    AHandFromAboveClearsTheSight();
    ThePalmLandsOnItsOwnSide();
    FingersAlongTheBarrelGoOverIt();
    TheUsualHoldIsNotTheBarrels();
    NothingElseIsTheBarrel();
}
