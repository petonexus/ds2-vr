// The left hand takes a long gun anywhere around it, is drawn at the game's own place and steers it only from there on.
#include "two_hands.h"

#include "core/barrel_hold.h"

namespace {

// The rifle of the fixture, its barrel 5 cm over the game's own hand.
const Gun& kRifle = kGuns[0];
const core::BarrelLine kBarrel{{.015f, -.70f, -.10f}, {0, -1, 0}};

struct Side {
    const char* name;
    Vec3 out, fingers;
};
const Side kSides[]{{"above", {0, 0, -1}, {.78f, -.62f, 0}}, {"left", {-1, 0, 0}, {0, -.62f, -.78f}}};

core::Pose Hand(const Side& side, float ahead, float off) {
    const auto palm = side.out * -1;
    const float length = core::Length(side.fingers);
    const auto knuckles = side.fingers * (1 / length);
    return {core::FromAxes(palm, knuckles * -1, core::Cross(palm, knuckles * -1)), Vec3{.015f, -ahead, -.10f} + side.out * off};
}

struct Rifle : Fixture {
    explicit Rifle(unsigned step_ms = 10, const Gun& gun = kRifle, bool knows = true) : Fixture(gun, step_ms) {
        weapon.barrel = kBarrel;
        input.grips[0] = core::Placed(right, {{}, {-.25f, -.05f, .1f}});
        weapon.aimed = knows;  // once, so that its own place is known
        if (knows) Hold(gun.hold);
        For(400);
        Check(trial.report().hold.has_value() == knows, "the game has shown its place");
    }
    void CloseAt(const core::Pose& hand) {
        input.curls[0] = {};
        input.grips[0] = core::Placed(right, hand);
        For(60);
        input.curls[0] = {.9f, 1, .8f};
    }
    float Turned() { return Degrees(*trial.report().current->gun_orientation, right.orientation); }
    bool AtItsPlace() { return trial.Supporting() && core::Length(Posed().position - kRifle.hold.position) < .004f; }
};

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_barrel_support.inl"
#else
const Vec3 kRifleGrips[]{kRifle.hold.position, {.01f, -.37f, -.05f}, {0, -.30f, -.05f}};
const Vec3 kHeavyGrips[]{core::kHeavyGunHold.position, core::kHeavyGunHold.position + Vec3{.02f, 0, 0}};
const Vec3 kHeavyMoves[]{core::kHeavyGunHold.position + Vec3{0, -.1f, 0}, core::kHeavyGunHold.position + Vec3{-.1f, 0, 0}};
#endif

void NearTheGripTheHandTakesTheGun() {
    for (const bool aimed : {true, false}) for (const unsigned step : {8u, 14u, 33u}) for (const auto& at : kRifleGrips) {
        const auto say = [&](const char* what) { return std::to_string(at.y) + " ahead, " + std::to_string(step) + " ms, aimed before " + std::to_string(aimed) + ": " + what; };
        Rifle f(step, kRifle, aimed);
        if (!aimed) f.weapon.barrel.reset(), f.weapon.mark = kRifle.hold;
        f.CloseAt({{}, at});
        for (unsigned ms = 0; ms < 3000; ms += step) {
            f.Frame();
            Check(f.trial.Supporting(), say("the closed hand holds the gun for as long as it is closed"));
        }
        Check(f.AtItsPlace(), say("and is drawn at the game's own place"));
        const auto& frame = *f.trial.report().current;
        Check(frame.own[0] > .99f && frame.curls[0].thumb > .8f && frame.curls[0].grip > .7f, say("with the thumb and the fingers closed around it"));
        f.input.curls[0] = {};
        f.For(600);
        Check(!f.trial.Supporting() && f.Turned() < .1f, say("until it opens"));
    }
}

void ClosingDoesNotTurnTheGunAndMovingDoes() {
    for (const auto& side : kSides) for (const float ahead : {.34f, .50f, .65f}) {
        Rifle f;
        f.CloseAt(Hand(side, ahead, .05f));
        f.For(500);
        Check(f.AtItsPlace() && f.Turned() < .1f, "closing it leaves the aim alone, which went " + std::to_string(f.Turned()));
        f.input.grips[0]->position = f.input.grips[0]->position + core::Rotate(f.right.orientation, {0, 0, -.05f});  // up
        f.For(500);
        const auto barrel = core::Rotate(core::Conjugate(f.right.orientation), core::Rotate(*f.trial.report().current->gun_orientation, {0, -1, 0}));
        Check(-barrel.z > .09f && -barrel.z < .20f && std::abs(barrel.x) < .02f, "the hand that lifts afterwards lifts the barrel");
        Check(f.AtItsPlace(), "and stays on the gun");
    }
}

void OtherMovesTakeNothing() {
    // A hand at the hip with a magazine to take, one in the air, and one with a magazine in it.
    for (const Vec3 at : {Vec3{.02f, -.22f, .38f}, {-.18f, -.21f, .39f}, {0, -.34f, -.30f}, {-.30f, -.30f, -.05f}, {0, -1.f, 0}}) {
        Rifle f;
        f.CloseAt({{}, at});
        f.For(300);
        Check(!f.trial.Supporting(), "a hand that closes away from the gun holds nothing: " + std::to_string(at.z));
    }
    Rifle open;
    open.CloseAt({{}, kRifleGrips[0]});
    open.input.curls[0] = {};
    open.For(300);
    Check(!open.trial.Supporting(), "nor does an open one beside it");
    Rifle bolt;
    bolt.trial.WaitForBolt(true);
    bolt.CloseAt(Hand(kSides[1], .20f, .05f));
    bolt.For(200);
    Check(!bolt.trial.Supporting(), "a hand on the waiting bolt pulls it");
    bolt.trial.WaitForBolt(false);
    bolt.For(200);
    Check(bolt.trial.Supporting(), "and takes the gun afterwards");
}

void ALostHandTakesTheGunBack() {
    Rifle f;
    f.CloseAt(Hand(kSides[0], .50f, .05f));
    f.For(300);
    f.input.grips[0]->position = f.input.grips[0]->position + core::Rotate(f.right.orientation, {0, 0, -.07f});
    f.For(400);
    const float turned = f.Turned();
    Check(turned > 8, "it steers");
    const auto hand = f.input.grips[0];
    f.input.grips[0].reset();
    f.For(300);
    Check(!f.trial.Supporting(), "no hand, no hold");
    f.input.grips[0] = hand;
    f.For(500);
    Check(f.AtItsPlace() && std::abs(f.Turned() - turned) < .2f, "the same place and the same aim when the headset sees it again");
}

// A hand closed around the far handle stays attached as the grip moves.
void TheHeavyGunIsKept() {
    const Gun heavy{"a heavy gun", 140, false, core::kHeavyGunHold};
    for (const Vec3 at : kHeavyGrips) {
        Fixture f(heavy);
        f.weapon.heavy = true;
        f.input.grips[0] = core::Placed(f.right, {{}, at});
        f.For(60);
        f.input.curls[0] = {.9f, 1, .8f};
        f.For(300);
        Check(f.trial.Supporting(), "his hand takes the far handle");
        for (const Vec3 to : kHeavyMoves) {
            f.input.grips[0] = core::Placed(f.right, {{}, to});
            f.For(500);
            Check(f.trial.Supporting(), "and keeps it while the closed hand moves about");
        }
    }
}

}  // namespace

int main() {
    NearTheGripTheHandTakesTheGun();
    ClosingDoesNotTurnTheGunAndMovingDoes();
    OtherMovesTakeNothing();
    ALostHandTakesTheGunBack();
    TheHeavyGunIsKept();
}
