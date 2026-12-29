// The grip of a hand grenade while the cameras lose the hand, by itself.
#include "xr/grenade_grip.h"

#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace {

void Check(bool ok, std::string_view why) {
    if (ok) return;
    std::fprintf(stderr, "grenade grip: %.*s\n", static_cast<int>(why.size()), why.data());
    std::exit(1);
}

struct Fist {
    xr::GrenadeGrip grip;
    xr::HandInput right;
    std::uint64_t now = 1000;
    float z = -.3f;
    bool follows = false;

    std::optional<core::Swing> Step(bool tracked, float squeeze, float speed = 0) {
        now += 10;
        z -= speed / 100;
        right.squeeze = squeeze;
        const auto swing = grip.Track(now, now, tracked ? std::optional(core::Pose{{}, {.1f, 1.4f, z}}) : std::nullopt,
                                      core::HeadSample{now, core::Quat{}, core::Vec3{0, 1.7f, 0}}, true, true, squeeze);
        follows = grip.Follow(now, true, tracked);
        return swing;
    }
    void For(int ms, bool tracked, float squeeze, float speed = 0) {
        for (; ms > 0; ms -= 10) Check(!Step(tracked, squeeze, speed), "a closed hand throws nothing");
    }
    std::uint8_t Arc() {
        core::PadSample pad{.time = now};
        grip.Pause(right, false, pad);
        return pad.keys.left_trigger;
    }
};

void ABackSwing() {
    for (const int lost : {10, 200, 480}) {
        Fist hand;
        hand.Step(true, 0);
        hand.For(100, true, .9f);
        hand.For(lost, false, .9f);
        Check(hand.follows, "the grip waits for a hand that comes back soon");
        hand.For(150, true, .9f, 2.5f);
        const auto swing = hand.Step(true, 0, 2.5f);
        Check(swing && core::Length(swing->velocity) > 2.4f && core::Length(swing->velocity) < 2.6f, "the swing after it throws");
    }
    Fist gone;
    gone.Step(true, 0);
    gone.For(100, true, .9f);
    gone.For(520, false, .9f);
    Check(!gone.follows, "and not for one that stays away");
    gone.For(150, true, .9f, 2.5f);
    Check(!gone.Step(true, 0, 2.5f), "which needs a new grip");
}

void OpenedOutOfSight() {
    struct Case { float speed; int wait; bool throws; };
    for (const auto& [speed, wait, throws] : {Case{2.5f, 80, true}, {2.5f, 120, false}, {.5f, 20, false}}) {
        Fist hand;
        hand.Step(true, 0);
        hand.For(100, true, .9f);
        hand.For(150, true, .9f, speed);
        hand.For(wait, false, .9f);
        const auto swing = hand.Step(false, 0);
        Check(swing.has_value() == throws && (!swing || swing->tick == hand.now), "only a stroke that has just ended throws");
        Check(hand.follows == throws, "and only that one goes on without the hand");
    }
    Fist jump;  // the hand comes back 15 cm further
    jump.Step(true, 0);
    jump.For(150, true, .9f);
    jump.For(60, false, .9f);
    jump.z -= .15f;
    jump.For(10, true, .9f);
    Check(!jump.Step(true, 0), "no speed is measured across the gap");
}

void TheArcWaits() {
    Fist hand;
    core::PadSample pad{.time = hand.now};
    constexpr std::string_view aimed = R"({"grenade": 78, "grenade_aimed": true})";
    hand.grip.Follow(hand.now, true, true);
    hand.grip.Apply(aimed, hand.right, true, false, pad);
    hand.right.squeeze = .9f;
    hand.grip.Apply(aimed, hand.right, true, false, pad);
    Check(pad.keys.left_trigger == 255, "the grip aims");
    hand.now += 100;
    Check(hand.grip.Follow(hand.now, true, false) && hand.Arc() == 255, "and goes on aiming out of sight");
    Check(!hand.grip.Follow(hand.now, false, false), "but not once the controller stops answering");
    hand.grip.Follow(hand.now, true, true);
    hand.right.squeeze = 0;
    Check(hand.Arc() == 0 && !hand.grip.Follow(hand.now, true, false), "nor once the grip opens");
}

}  // namespace

int main() {
    ABackSwing();
    OpenedOutOfSight();
    TheArcWaits();
}
