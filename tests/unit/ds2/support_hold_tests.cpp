// The left hand goes to the place where the game itself holds each long gun.
#include <initializer_list>

#include "two_hands.h"

namespace {

void ThePoseGivesTheHold() {
    for (const auto& gun : kGuns) {
        Fixture f(gun);
        f.Hold(gun.hold);
        const auto hold = ds2::HoldOf(f.pose);
        Check(hold && core::Length(hold->position - gun.hold.position) < .001f && Degrees(hold->orientation, gun.hold.orientation) < .2f,
              std::string(gun.what) + ": the hold comes back out of the pose");
        f.pose.hands[0].reset();
        Check(!ds2::HoldOf(f.pose), "no hold without the fingers of both hands");
        f.Apart();
        f.pose.hands[0] = f.pose.hands[1];
        f.pose.joints[2] = f.pose.joints[5];
        Check(!ds2::HoldOf(f.pose), "nor with both hands in one place");
    }
}

// The second handle of a gun that lies along the thumb is farther away than any fore-end, and a rifle never has one there.
void AHeavyGunMayHoldTheHandsFartherApart() {
    Fixture f(kGuns[0]);
    f.Hold(core::kHeavyGunHold);
    const auto hold = ds2::HoldOf(f.pose);
    Check(hold && core::Length(hold->position - core::kHeavyGunHold.position) < .001f, "80 cm along the thumb");
    f.Hold({{}, {-.158f, -.772f, -.104f}});
    Check(!ds2::HoldOf(f.pose), "but not along the knuckles");
}

// 30 to 120 poses a second. The support asks for the aim, and the game raises the gun and rests its hands on it.
void EveryGunGetsItsOwnHold() {
    for (const unsigned step : {8u, 14u, 33u}) for (const auto& gun : kGuns) {
        const auto say = [&](const char* what) { return std::string(gun.what) + " at " + std::to_string(step) + " ms: " + what; };
        Fixture f(gun, step);
        f.Frame();
        f.input.curls[0] = {.2f, 1, 0};  // the index finger and the thumb stay off the controller
        f.For(100);
        Check(f.trial.Supporting() && !f.trial.report().hold, say("held at the general place before the game has aimed it"));
        const auto general = core::SupportGrip({}, true, gun.launcher);
        const auto first = f.Posed().position - general.position;
        Check(core::Length(first) < .005f, say("which is where the hand is") + ", off by " + std::to_string(first.x) + " " +
                                               std::to_string(first.y) + " " + std::to_string(first.z));
        Check(f.trial.report().current->own[0] > .99f, say("with the player's own fingers"));
        // The hands on their way, 150 ms, and then at rest.
        f.weapon.aimed = true;
        const auto from = core::Pose{general.orientation, {-.2f, -.1f, .15f}};
        for (float part = 0; part < 1; part += static_cast<float>(f.step) / 150) {
            f.Hold({core::Between(from.orientation, gun.hold.orientation, part), from.position + (gun.hold.position - from.position) * part});
            f.Frame();
            Check(!f.trial.report().hold, say("a hand on its way is no hold"));
        }
        f.Hold(gun.hold);
        auto last = f.Posed().position;
        for (unsigned ms = 0; ms < 700; ms += f.step) {
            f.Frame();
            const auto now = f.Posed().position;
            Check(core::Length(now - last) < .004f * f.step, say("the hand glides there"));
            last = now;
        }
        const auto held = f.Posed();
        Check(core::Length(held.position - gun.hold.position) < .003f && Degrees(held.orientation, gun.hold.orientation) < 1,
              say("the hand is where the game holds this gun"));
        // The rifle animation can leave the thumb and index finger open. Check that they close around the grip.
        const auto& around = *f.trial.report().current;
        if (gun.launcher) Check(around.own[0] < .01f, say("with the fingers of the game around it"));
        else Check(around.own[0] > .99f && around.curls[0].thumb > .8f && around.curls[0].index > .7f && around.curls[0].grip > .7f,
                   say("with the fingers and the thumb closed around it"));
        Check(f.trial.report().current->own[1] > .99f, say("and the right hand's are the player's"));
        // Between shots the game may lower the gun. The place stays and the fingers go back to the player's.
        f.weapon.aimed = false;
        f.Apart();
        f.For(600);
        Check(core::Length(f.Posed().position - gun.hold.position) < .003f, say("the hold is kept"));
        Check(f.trial.report().current->own[0] > .99f, say("without the game's fingers in the air"));
        // Another gun, and this one again: at its place from the first frame.
        const auto mine = f.weapon;
        f.weapon = {900, decima::WeaponGrip::LongGun, false, 900};
        f.input.curls[0].grip = 0;
        f.For(100);
        Check(!f.trial.report().hold, say("another gun has no hold of this one"));
        f.weapon = mine;
        f.For(100);
        f.input.grips[0] = core::Placed(f.right, gun.hold);
        f.Frame();
        f.input.curls[0].grip = 1;
        f.Frame();
        f.Frame();
        Check(f.trial.Supporting() && core::Length(f.Posed().position - gun.hold.position) < .003f, say("known from the start the next time"));
    }
}

// What the game showed with four guns, in the trials 001-r24hold and 004-r24hold of 22 December 2026.
void TheModelMarksWhereTheGameHoldsAGun() {
    struct Seen { std::uint16_t gun; core::Pose hold; };
    for (const auto& [gun, hold] : {Seen{19, {{-.1558f, .4981f, .0989f, .8472f}, {-.0055f, -.3094f, .0136f}}},
                                    Seen{34, {{-.1145f, .5766f, .1099f, .8015f}, {-.0006f, -.1968f, -.0268f}}},
                                    Seen{37, {{-.3467f, .6470f, .2775f, .6198f}, {-.0154f, -.2515f, .0484f}}},
                                    Seen{47, {{-.3541f, .5588f, .1776f, .7286f}, {-.0167f, -.3609f, -.0310f}}},
                                    Seen{158, {{-.3516f, .5623f, .1664f, .7297f}, {-.0140f, -.3872f, -.0269f}}}}) {
        const auto mark = ds2::ModelHold(gun);
        Check(mark && core::Length(mark->position - hold.position) < .045f && Degrees(mark->orientation, hold.orientation) < 30,
              "gun " + std::to_string(gun) + ": the mark is within 4.5 cm of the game's own hand");
    }
    for (const std::uint16_t gun : std::initializer_list<std::uint16_t>{0, 39, 43, 57, 140, 144, 149, 204}) Check(!ds2::ModelHold(gun), "a gun without a mark has no such place");
    const auto pistol = ds2::ModelHold(66);
    Check(pistol && core::Length(pistol->position - core::SupportGrip({}, false).position) < .001f, "a launcher held as a pistol");
}

// Its handle lies below the tube and to its left. The general place, 30 cm ahead, is in the air there.
void AHandHoldsARocketLauncherByItsHandle() {
    for (const std::uint16_t id : std::initializer_list<std::uint16_t>{68, 70, 73, 75}) {
        const auto mark = *ds2::ModelHold(id);
        for (const bool known : {false, true}) {
            Fixture f({"a rocket launcher", id, false, mark});
            if (known) f.weapon.mark = mark;
            f.input.grips[0] = core::Placed(f.right, mark);
            f.Frame();
            f.input.curls[0].grip = 1;
            f.For(300);
            const float off = core::Length(f.Posed().position - mark.position);
            Check(f.trial.Supporting() && (known ? off < .003f : off > .12f),
                  "gun " + std::to_string(id) + ": the hand holds the handle when the model marks it, off by " + std::to_string(off));
        }
    }
}

// A launcher whose place is not known yet leaves the hand at its controller, and the hand glides from there.
void ALaunchersHandGlidesFromItsController() {
    const auto& gun = kGuns[2];
    Fixture f(gun);
    const core::Pose mine{About({0, 0, 1}, 5), {-.03f, -.22f, .05f}};
    f.input.grips[0] = core::Placed(f.right, mine);
    f.Frame();
    f.input.curls[0].grip = 1;
    f.For(300);
    Check(f.trial.Supporting() && core::Length(f.Posed().position - mine.position) < .003f, "the hand is where the player closed it");
    auto last = f.Posed().position;
    f.weapon.aimed = true;
    f.Hold(gun.hold);
    for (int i = 0; i != 60; ++i) {
        f.Frame();
        const auto now = f.Posed().position;
        Check(core::Length(now - last) < .025f, "a place that becomes known does not make the hand jump");
        last = now;
    }
    Check(core::Length(last - gun.hold.position) < .003f, "and the hand arrives there");
}

// A handle far from the general place takes a hand that closes right on it.
void AHandClosesOnTheRealHandle() {
    const Gun far{"a far handle", 141, false, {About({0, 1, 0}, 0), {-.24f, -.34f, -.10f}}};
    for (const bool known : {false, true}) {
        Fixture f(far);
        f.weapon.aimed = true;
        if (known) f.Hold(far.hold);
        f.For(300);
        f.weapon.aimed = false;
        f.input.grips[0] = core::Placed(f.right, far.hold);
        f.Frame();
        f.input.curls[0].grip = 1;
        f.Frame();
        f.Frame();
        Check(f.trial.Supporting() == known, "a hand on the measured handle holds the gun, and one in the air does not");
        if (!known) continue;
        const auto barrel = [&](core::Quat q) { return core::Rotate(q, {0, -1, 0}); };
        for (int i = 0; i != 40; ++i) f.Frame();
        Check(core::Dot(barrel(*f.trial.report().current->gun_orientation), barrel(f.right.orientation)) > .9999f,
              "and a handle beside the barrel does not pull the aim");
    }
}

// The game's hands move a little while it aims, so a place 8 cm beside the barrel is now under that limit and now over it.
void AGunAtTheLimitKeepsItsAim() {
    const Gun gun{"a handle 8 cm beside the barrel", 142, false, {About({0, 1, 0}, 70), {-.08f, -.30f, 0}}};
    for (const unsigned step : {8u, 14u, 33u}) {
        Fixture f(gun, step);
        f.weapon.aimed = true;
        const auto breathe = [&](unsigned ms) {  // 3 mm to either side in 2 s
            f.Hold({gun.hold.orientation, {-.08f + .003f * std::sin(ms * .00314159f), -.30f, 0}});
            f.Frame();
        };
        for (unsigned ms = 0; ms < 2000; ms += step) breathe(ms);
        Check(f.trial.report().hold.has_value(), "the breathing hand has taught its place");
        f.input.grips[0] = core::Placed(f.right, gun.hold);
        f.Frame();
        f.input.curls[0].grip = 1;
        for (unsigned ms = 0; ms < 600; ms += step) breathe(ms);
        Check(f.trial.Supporting(), "the hand holds the handle");
        const auto aim = *f.trial.report().current->gun_orientation;
        for (unsigned ms = 600; ms < 6000; ms += step) {
            breathe(ms);
            const float off = Degrees(*f.trial.report().current->gun_orientation, aim);
            Check(off < 1, "two still hands keep the aim, which went " + std::to_string(off) + " degrees at " + std::to_string(ms) + " ms, " +
                               std::to_string(step) + " ms a pose");
        }
    }
}

// What must not teach a hold: a hand that carries something, a gun that is not aimed, a pistol, a moment without the fingers.
void OnlyAnAimedLongGunTeaches() {
    const auto& gun = kGuns[0];
    Fixture busy(gun);
    busy.weapon.aimed = true;
    busy.Hold(gun.hold);
    for (int i = 0; i != 60; ++i) {
        busy.input.tick += 10;
        busy.trial.Submit(busy.input, busy.input.tick);
        busy.trial.Observe(busy.pose, kAnchor, {true, false}, busy.input.tick, busy.weapon);
    }
    Check(!busy.trial.report().hold, "a left hand with cargo is not on the gun");
    Fixture lowered(gun);
    lowered.Hold(gun.hold);
    lowered.For(600);
    Check(!lowered.trial.report().hold, "a gun that is not aimed teaches nothing");
    Fixture pistol(gun);
    pistol.weapon.grip = decima::WeaponGrip::Pistol;
    pistol.weapon.aimed = true;
    pistol.Hold(gun.hold);
    pistol.For(600);
    Check(!pistol.trial.report().hold, "a pistol keeps its own support");
    Fixture gaps(gun);
    gaps.weapon.aimed = true;
    gaps.Hold(gun.hold);
    const auto fingers = gaps.pose.hands[0];
    for (int i = 0; i != 60; ++i) {
        gaps.pose.hands[0] = i % 8 ? fingers : std::nullopt;
        gaps.Frame();
    }
    Check(!gaps.trial.report().hold, "80 ms at a time are no rest");
    gaps.pose.hands[0] = fingers;
    gaps.For(150);
    Check(gaps.trial.report().hold.has_value(), "and then it is learned");
}

}  // namespace

int main() {
    ThePoseGivesTheHold();
    TheModelMarksWhereTheGameHoldsAGun();
    AHandHoldsARocketLauncherByItsHandle();
    AHeavyGunMayHoldTheHandsFartherApart();
    ALaunchersHandGlidesFromItsController();
    EveryGunGetsItsOwnHold();
    AHandClosesOnTheRealHandle();
    AGunAtTheLimitKeepsItsAim();
    OnlyAnAimedLongGunTeaches();
}
