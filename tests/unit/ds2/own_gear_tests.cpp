// The backpack fades when it comes round into the view, and stays whole behind him.
#include "ds2/own_gear.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "own gear: %s\n", why);
    std::exit(1);
}

constexpr float kDegree = std::numbers::pi_v<float> / 180;

// A pack 50 cm wide, 30 deep and 60 high, 5 cm behind the trunk's middle, with the trunk turned to the left and bent over. The
// eyes are 20 cm above and before its top, as in the run S075 with the player on his feet, in a world far from its middle.
struct Player {
    float turned = 0, bent = 0, high = 1.15f;
    float looks = 0, looks_up = 0;
    float behind = .20f;  // the middle of the pack from the trunk

    decima::WornBox Pack() const {
        const float a = turned * kDegree, b = bent * kDegree;
        const core::Vec3 right{std::cos(a), std::sin(a), 0}, level{-std::sin(a), std::cos(a), 0}, high_up{0, 0, 1};
        const auto forward = level * std::cos(b) - high_up * std::sin(b), up = high_up * std::cos(b) + level * std::sin(b);
        const auto at = high_up * 1.f + up * (high - 1) - forward * behind;  // the trunk bends at the hips, a metre up
        return {nullptr, {{100 + at.x, 200 + at.y, 50 + at.z}, right, forward, up}, {-.25f, -.15f, -.3f}, {.25f, .15f, .3f}, 1};
    }
    ds2::HeadNow Head() const {
        const float a = looks * kDegree, b = looks_up * kDegree;
        const core::Vec3 level{-std::sin(a), std::cos(a), 0}, up{0, 0, 1};
        return {{100, 200.10, 51.62}, {std::cos(a), std::sin(a), 0}, up * std::cos(b) - level * std::sin(b), level * std::cos(b) + up * std::sin(b)};
    }
    float Light() const { return ds2::SeeGear(Pack(), Head()).light; }
};

void BehindHimItIsWhole() {
    for (const float turned : {-25.f, 0.f, 25.f})
        for (const float bent : {0.f, 15.f})
            for (const float looks_up : {-30.f, 0.f, 30.f})
                Check(Player{turned, bent, 1.15f, 0, looks_up}.Light() > (turned && bent && looks_up < 0 ? .6f : .999f), "a walk keeps the backpack whole");
    Check(Player{0, 0, 1.6f}.Light() == 1, "and a high load behind his head");
}

void RoundInTheViewItGoes() {
    Check(Player{85, 0}.Light() < .2f && Player{-85, 0}.Light() < .2f, "a trunk that turns to throw brings it beside his face");
    Check(Player{0, 80}.Light() < .1f, "one that folds over an edge brings it under his chin");
    Check(Player{0, 0, 1.45f, 110}.Light() < .1f, "and a look over the shoulder has it before the eyes");
    float before = 1;
    for (float turned = 0; turned <= 90; turned += 1) {
        const float light = Player{turned, 0}.Light();
        Check(std::abs(before - light) < .25f, "it goes bit by bit");
        before = light;
    }
}

// A glance down to the right can bring the pack into view at a distance.
void ALookOverTheShoulderSeesBehindHim() {
    for (const float looks : {-54.f, -62.f, -71.f})
        for (const float down : {-3.f, -18.f}) {
            const Player box{75, 0, 1.25f, looks, down, .62f};
            Check(box.Light() < .15f, "the box on his back is out of the way of a look over the shoulder");
            Check(Player{-75, 0, 1.25f, -looks, down, .62f}.Light() < .15f, "on the other side too");
        }
    for (const float looks : {-35.f, 0.f, 35.f})
        for (const float down : {-30.f, 0.f}) Check(Player{0, 0, 1.25f, looks, down, .62f}.Light() == 1, "and whole while he looks ahead");
}

void FarFromTheEyesItStays() {
    Check(Player{85, 0, .5f, 0, -60}.Light() == 1, "what hangs at his legs covers nothing");
}

void TheMeasures() {
    // A small thing 30 cm ahead and 30 to the right is seen at 45 degrees, 9 inside the edge.
    const decima::WornBox tool{nullptr, {{.3, .3, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {-.001f, -.001f, -.001f}, {.001f, .001f, .001f}, 1};
    const auto seen = ds2::SeeGear(tool, {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}, {0, 1, 0}});
    Check(std::abs(seen.inside - 9) < .5f && std::abs(seen.off - .424f) < .01f && seen.light < .01f, "from the edge of the view and from the eyes");
}

void WhatLeftTheHandStaysWhole() {
    ds2::HeldPieces held;
    const int thrown = 0, other = 0;
    Check(held.Least(&thrown, 100) == 0 && held.Least(nullptr, 100) == 0, "nothing was held yet");
    held.Holds(&thrown, 100);
    held.Holds(&other, 100);
    held.Holds(&other, 900);
    Check(held.Least(&thrown, 100) == 1 && held.Least(&thrown, 400) == 1, "a piece that flies away is not faded as it leaves");
    // One that he put on his back, looked at in every frame from there on.
    float before = 1;
    for (std::uint64_t now = 100; now <= 3000; now += 14) {
        const float least = held.Least(&thrown, now);
        Check(least <= before && before - least < .05f, "it fades again bit by bit");
        before = least;
    }
    Check(before == 0 && held.Least(&thrown, 1500) == 0, "and all the way, although he never looks away");
    Check(held.Least(&other, 1500) == 1, "while the hand holds on to the other");
    Check(held.Least(&other, 1500, {true}) == 0, "on the board the view decides about what he wears on an arm too");
}

// Arm-mounted containers can block an over-the-shoulder view.
void ARackOnTheArmGoesAsHeLooksBehindHim() {
    ds2::HeldPieces held;
    const int rack = 0, tool = 0;
    constexpr float kNoHand = 9;
    // The right hand reaches for the rack on the left arm while the left hand hangs at its side.
    const auto least = [&](const int& piece, std::uint64_t now, bool over, float hand) { return held.Least(&piece, now, {false, over, {.1f, hand}}); };
    held.Holds(&rack, 1000, 0);
    held.Holds(&tool, 1000);
    Check(least(rack, 1010, true, kNoHand) == 0, "the view decides about a rack on the arm, although the hand of that arm is beside it");
    Check(least(rack, 1010, false, kNoHand) == 1, "but not as he looks down at the arm");
    Check(least(tool, 1010, true, kNoHand) == 1, "nor about what a hand or the waist holds");
    Check(least(rack, 1010, true, .35f) == 1 && least(rack, 1010, true, 0) == 1, "with a hand at the rack he can see what he takes");
    float before = 1;
    for (float hand = .35f; hand < .5f; hand += .01f) {
        const float now = least(rack, 1010, true, hand);
        Check(now <= before && before - now < .2f, "and it does not flicker where the hand is about there");
        before = now;
    }
    Check(before == 0, "a hand farther off changes nothing");
    held.Holds(&rack, 1012, 1);
    Check(held.Least(&rack, 1014, {false, true, {.1f, kNoHand}}) == 1 && held.Least(&rack, 1014, {false, true, {kNoHand, .1f}}) == 0,
          "and the other way round on his right arm");
    held.Holds(&rack, 1020);
    Check(least(rack, 1030, true, kNoHand) == 1, "off the arm and in the hand it is whole at once");
    held.Reads(2000);
    held.Holds(&rack, 2000, 0);
    held.Reads(2200);
    Check(least(rack, 2200, true, kNoHand) == 0, "a slow frame does not show it while the slots are read again");
    held.Reads(2214);
    Check(least(rack, 2214, true, kNoHand) == 1, "and as it falls off the arm it is whole");
    const decima::WornBox box{nullptr, {{10, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, 0, 1}}, {-.1f, -.2f, 0}, {.1f, .2f, .5f}, 1};
    Check(std::abs(ds2::FromBox(box, {10, .4, .2}) - .3f) < .001f && ds2::FromBox(box, {10.1, 0, .2}) == 0, "how far a hand is from the box");
}

// Look back over the left arm with both hands on the rope.
void OnTheRopeBothSidesGo() {
    ds2::HeldPieces held;
    const int left = 0, right = 0, hand = 0;
    held.Holds(&left, 1000, 0);
    held.Holds(&right, 1000, 1);
    held.Holds(&hand, 1000);
    for (const float other : {.36f, .38f, .43f, .46f, .50f})
        for (const int* rack : {&left, &right})
            Check(held.Least(rack, 1010, {false, true, {other, other}, true}) == 0, "a hand on the rope is not there to take the rack");
    Check(held.Least(&hand, 1010, {false, true, {9, 9}, true}) == 1, "what a hand holds stays");
    Check(held.Least(&left, 1010, {false, false, {9, 9}, true}) == 0, "a landing hides the arms, so their racks too");
}

// The simulator's S060 / 001 climb and 210114 / 001 rope-right: a folded box hung in the air at his right hip.
void WhatHangsAtHisWaistGoesWithHisBody() {
    ds2::HeldPieces held;
    const int box = 0, hand = 0;
    held.Reads(1000);
    held.Holds(&box, 1000, ds2::HeldPieces::kWaist);
    held.Holds(&hand, 1000);
    Check(held.Least(&box, 1010) == 1 && held.Least(&box, 1010, {false, true, {9, 9}}) == 1, "with his body there it is whole wherever he looks");
    Check(held.Least(&box, 1010, {false, false, {9, 9}, true}) == 0 && held.Least(&box, 1010, {false, true, {0, 0}, true}) == 0,
          "with nothing but his hands drawn it goes, in a climb and in a look back on the rope");
    Check(held.Least(&hand, 1010, {false, false, {9, 9}, true}) == 1, "and what a hand holds stays");
    Check(held.Arm(&box) == -1 && held.Place(&box) == ds2::HeldPieces::kWaist && held.Place(&hand) == -1, "no arm carries it");
    held.Holds(&box, 1020);
    Check(held.Least(&box, 1030, {false, false, {9, 9}, true}) == 1, "taken into the hand it is whole at once");
}

// The racks stay in peripheral vision while riding the board.
void ALookAtTheArmShowsItsRack() {
    ds2::ArmLook look;
    std::uint64_t now = 100000;
    const auto stays = [&](float aside, int ms) {
        float light = 0;
        for (int i = 0; i < ms; i += 11) light = look.Follow(aside, now += 11);
        return light;
    };
    for (const float aside : {34.f, 40.f, 41.f, 42.f, 44.f, 60.f, 34.f}) Check(stays(aside, 2000) == 0, "a bend he looks into shows no rack");
    Check(stays(15, 200) == 0 && stays(50, 100) == 0, "nor does a glance that passes over it");
    Check(stays(15, 700) == 1, "a look at it shows it");
    for (int i = 0; i < 40; ++i) Check(stays(i % 2 ? 24.f : 33.f, 60) == 1, "and it does not flicker at the limit");
    Check(stays(60, 300) == 1 && stays(20, 60) == 1, "nor for a glance at the road");
    Check(stays(60, 800) == 0, "away from it it goes");
    for (int i = 0; i < 40; ++i) Check(stays(i % 2 ? 24.f : 33.f, 60) == 0, "and does not come back at the limit");
    float before = 0;
    for (int i = 0; i < 100; ++i) {
        const float light = look.Follow(10.f, now += 11);
        Check(light >= before && light - before < .06f, "it comes bit by bit");
        before = light;
    }
    for (int i = 0; i < 40; ++i) Check(look.Follow({}, now += 11) == 1, "frames in which the game did not ask change nothing");
    for (int i = 0; i < 200; ++i) look.Follow({}, now += 11);
    Check(look.Follow({}, now += 11) == 0, "but a rack that is gone is forgotten");

    ds2::HeldPieces held;
    const int rack = 0, tool = 0;
    held.Holds(&rack, 1000, 0);
    held.Holds(&tool, 1000);
    ds2::WornLook ride{true};
    Check(held.Least(&rack, 1010, ride) == 0, "on the board the view decides");
    ride.looks = 1;
    Check(held.Least(&rack, 1010, ride) == 1 && held.Least(&tool, 1010, ride) == 0, "but for the arm that he looks at");
    Check(held.Arm(&rack) == 0 && held.Arm(&tool) == -1, "and only what an arm carries is looked for there");
    held.Reads(2000);
    held.Reads(2014);
    Check(held.Arm(&rack) == -1, "not what has left it for his back");
    const decima::WornBox box{nullptr, {{10, 1, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, {-.1f, -.1f, -.1f}, {.1f, .1f, .1f}, 1};
    const ds2::HeadNow ahead{{10, 0, 0}, {1, 0, 0}, {0, 0, 1}, {0, 1, 0}}, aside{{9, 0, 0}, {1, 0, 0}, {0, 0, 1}, {0, 1, 0}};
    Check(ds2::FromLook(box, ahead) < .1f && std::abs(ds2::FromLook(box, aside) - 45) < .1f, "how far a box is from the middle of the view");
}

}  // namespace

int main() {
    OnTheRopeBothSidesGo();
    WhatHangsAtHisWaistGoesWithHisBody();
    ALookAtTheArmShowsItsRack();
    ARackOnTheArmGoesAsHeLooksBehindHim();
    WhatLeftTheHandStaysWhole();
    TheMeasures();
    BehindHimItIsWhole();
    RoundInTheViewItGoes();
    ALookOverTheShoulderSeesBehindHim();
    FarFromTheEyesItStays();
}
