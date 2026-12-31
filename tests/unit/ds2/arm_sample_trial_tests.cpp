#include "ds2/arm_sample_trial.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/support_grip.h"
#include "ds2/player_fit.h"
#include "../magazine_models.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "arm sample trial: %s\n", why);
    std::exit(1);
}

struct Fixture {
    decima::ArmPoseSample pose{{123, 16, {1, 2, 3, 6, 7, 8}}, {}};
    ds2::ArmAnchor anchor{{0, .1f, 1.6f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    ds2::ArmSampleTrial trial;
    ds2::ArmPacket input{};
    ds2::Equipment pistol{1, decima::WeaponGrip::Pistol};

    Fixture() {
        pose.spine = {core::Vec3{0, 0, 1}, {0, 0, 1.08f}, {0, 0, 1.16f}, {0, 0, 1.24f}};
        for (int side = 0; side != 2; ++side) {
            const float x = side ? .18f : -.18f;
            pose.joints[side * 3].model = {x, 0, 1.30f};
            pose.joints[side * 3 + 1].model = {x, 0, 1.02f};
            pose.joints[side * 3 + 2].model = {x, .24f, 1.02f};
        }
        Check(trial.Begin(1000, 5, 5000), "start a pose lease");
        input.id = trial.id();
        input.tick = 1000;
        input.head = core::Pose{};
        input.grips[1] = core::Pose{{}, {.2f, -.24f, -.36f}};
        input.grips[0] = core::SupportGrip(*input.grips[1], false);
    }

    bool Frame(std::array<bool, 2> holding = {}, ds2::Equipment equipment = {},
               ds2::ArmView view = ds2::ArmView::OnFoot) {
        input.tick += 10;
        Check(trial.Submit(input, input.tick) == ds2::ArmPacketReply::Accepted, "accept a newer controller packet");
        return trial.Observe(pose, anchor, holding, input.tick, equipment, view);
    }
};

void LightAimDamping() {
    const auto before = ds2::PlayerFit();
    const auto enabled = core::Fit::FromJson(R"({"version":4,"aim_weight":1})");
    Check(enabled.has_value(), "a saved experimental aiming preference");
    const ds2::Equipment rifle{2, decima::WeaponGrip::LongGun, false, 10, true};
    const ds2::Equipment heavy{2, decima::WeaponGrip::LongGun, false, 158, true, true};
    for (const auto& gun : {rifle, heavy}) for (bool use : {false, true}) for (bool two : {false, true}) {
        ds2::SetPlayerFit(use ? *enabled : before);
        Fixture f;
        if (gun.heavy) f.input.grips[1]->position = {.2f, -.40f, .05f};
        const auto frame = [&](float x, ds2::Equipment weapon, ds2::ArmView view = ds2::ArmView::OnFoot) {
            const core::Quat raw{x, 0, 0, std::sqrt(1 - x * x)};
            f.input.grips[1]->orientation = raw;
            f.input.grips[0] = gun.heavy ? core::Placed(*f.input.grips[1], core::kHeavyGunHold) : core::SupportGrip(*f.input.grips[1], true);
            Check(f.Frame({}, weapon, view), "tracked rifle pose");
            const auto& current = *f.trial.report().current;
            Check(current.gun_orientation && current.arms[1], "report the orientation of the posed gun");
            Check(f.trial.right_input()->orientation.x == x, "gestures keep the real shooting wrist");
            return current.gun_orientation->x;
        };
        frame(0, gun);
        if (two) f.input.curls[0].grip = 1;
        for (int i = 0; i < 50; ++i) frame(0, gun);
        Check(f.trial.Supporting() == two, "the preference leaves the support grip alone");
        const float small = frame(.001f, gun);
        if (use) Check(small > 0 && small < .0007f, "a fine movement has a little weight with one or two hands");
        else Check(std::abs(small - .001f) < .00001f, "existing profiles keep the usual direct response");
        Check(std::abs(frame(.25f, gun) - .25f) < .0001f, "a target change stays direct");
        auto other = gun;
        other.entity = 7;
        Check(std::abs(frame(.251f, other) - .251f) < .00001f, "a new weapon cannot inherit the old motion");
        f.input.curls[0].grip = 0;
        f.input.magazine = true;
        Check(std::abs(frame(.252f, other) - .252f) < .00001f, "magazine handling follows the controller");
        f.input.magazine = false;
        f.trial.WaitForBolt(true);
        Check(std::abs(frame(.253f, other) - .253f) < .00001f, "bolt handling is direct");
        f.trial.WaitForBolt(false);
        other.aimed = false;
        Check(std::abs(frame(.254f, other) - .254f) < .00001f, "lowering the weapon clears the history");
        other.aimed = true;
        Check(std::abs(frame(.255f, other) - .255f) < .00001f, "aiming again starts at the real pose");
        Check(std::abs(frame(.256f, other, ds2::ArmView::Cab) - .256f) < .00001f, "no damping in a vehicle");
    }
    ds2::SetPlayerFit(*enabled);
    Fixture f;
    const auto submit = [&](std::uint64_t tick, float x) {
        f.input.tick = tick;
        f.input.grips[1]->orientation = {x, 0, 0, std::sqrt(1 - x * x)};
        return f.trial.Submit(f.input, tick);
    };
    const auto observe = [&](std::uint64_t now) {
        Check(f.trial.Observe(f.pose, f.anchor, {}, now, rifle), "observe a new or repeated controller sample");
        const auto& angle = f.trial.report().current->gun_orientation;
        Check(angle.has_value(), "the posed gun has an orientation");
        return angle->x;
    };
    Check(f.Frame({}, rifle) && observe(1020) == 0, "another model pose before the next controller packet");
    Check(submit(1020, .1f) == ds2::ArmPacketReply::Accepted, "fresh packet on the same model clock tick");
    Check(std::abs(observe(1020) - .1f) < .00001f, "the new target is direct even on a repeated model tick");
    Check(submit(1020, .2f) == ds2::ArmPacketReply::Stale, "one packet per controller tick");
    Check(std::abs(observe(1020) - .1f) < .00001f, "a stale packet cannot replace the new target");
    for (unsigned t = 1030; t < 1120; t += 10) observe(t);
    Check(submit(1120, .101f) == ds2::ArmPacketReply::Accepted, "controller resumes after 100 ms");
    Check(std::abs(observe(1120) - .101f) < .00001f, "model frames do not hide a controller gap");
    ds2::SetPlayerFit(before);
}

void ABriefNativeFingerGapKeepsTheTrackedWrist() {
    Fixture f;
    f.input.head.reset();
    const auto native_wrist = f.pose.joints[2].model;
    f.pose.hands[0] = decima::ArmPoseSample::Hand{native_wrist + core::Vec3{0, .09f, .03f},
                                               native_wrist + core::Vec3{0, .10f, 0},
                                               native_wrist + core::Vec3{0, .08f, -.04f}, {}};
    Check(f.Frame(), "establish the left wrist geometry from the native hand");
    const auto before = f.trial.report().current->arms[0];
    f.pose.hands[0].reset();
    Check(f.Frame(), "the arm pose is valid while the native hand reference is absent");
    const auto after = f.trial.report().current->arms[0];
    Check(before && after && core::Length(before->ik.solved_wrist - after->ik.solved_wrist) < .001f &&
          core::Length(before->ik.solved_elbow - after->ik.solved_elbow) < .001f,
          "dropping native finger observations cannot move a tracked wrist or its elbow");
}

void HeadLossStopsBody() {
    Fixture f;
    for (int i = 0; i < 15; ++i) Check(f.Frame(), "valid tracked head drives the body");
    Check(f.trial.report().current->torso.has_value(), "there is a torso before tracking loss");
    f.input.head.reset();
    Check(f.Frame() && !f.trial.report().current->torso && f.trial.report().current->arms[0],
          "loss of the head yields the torso but an independently tracked hand still works");
    f.input.grips = {};
    Check(!f.Frame(), "a neutral packet stops writing the body");
    f.input.head = core::Pose{};
    Check(f.Frame() && f.trial.report().current->torso, "resume the torso with a new head even when no hands are available");
}

void MountingEasesTheTrunk() {
    // On foot the shoulders hang from the drawn eyes, 10 cm behind the head. A ride seats them under the head itself.
    // The same head over the same hips must not see the trunk jump when only the view changes.
    using ds2::ArmView;
    for (const auto ride : {ArmView::Board, ArmView::Vehicle}) {
        Fixture f;
        f.input.head = core::Pose{{}, {0, 0, -.1f}};
        const auto middle = (f.pose.joints[0].model + f.pose.joints[3].model) * .5f;
        const auto chest = [&] { return core::Apply(f.trial.report().current->torso->spine.back(), middle); };
        const auto arms = [&] { return core::Apply(f.trial.report().current->torso->shoulders, middle); };
        for (int i = 0; i < 30; ++i) Check(f.Frame(), "stand on foot");
        const auto stood = chest();
        for (const auto view : {ride, ArmView::OnFoot}) {
            auto was = chest(), held = arms();
            for (int i = 0; i < 100; ++i) {
                Check(f.Frame({}, {}, view), "keep the body while the view changes");
                Check(core::Length(chest() - was) < .03f && core::Length(arms() - held) < .03f,
                      "getting on or off cannot move the trunk several centimetres in one frame");
                was = chest(), held = arms();
            }
            const auto own = ds2::StandUnderHead(f.pose, f.anchor, *f.input.head, 1, view);
            Check(own && core::Length(chest() - core::Apply(own->spine.back(), middle)) < .001f,
                  "the trunk settles where the new view wants it");
        }
        Check(core::Length(chest() - stood) < .001f, "back on foot the trunk stands where it stood");
    }
}

// In the cab the trunk comes up from the seat to under his eyes, after the second in which these learn their place, and slowly.
void TheDriverGrowsOutOfTheSeat() {
    using ds2::ArmView;
    Fixture f;
    f.input.head = core::Pose{{}, {0, 0, -.1f}};
    const core::Vec3 sits{0, 0, -.55f};
    for (auto& joint : f.pose.joints) joint.model = joint.model + sits;
    for (auto& joint : *f.pose.spine) joint = joint + sits;
    f.pose.legs = decima::ArmPoseSample::Legs{{0, 0, .42f}, {{{core::Vec3{-.09f, 0, .38f}, {-.1f, .38f, .50f}, {-.1f, .62f, .17f}},
                                                              {core::Vec3{.09f, 0, .38f}, {.1f, .38f, .50f}, {.1f, .62f, .17f}}}}};
    f.anchor.eyes = {0, .1f, 1.18f};  // 43 cm over the shoulders that the game has for him
    const auto middle = (f.pose.joints[0].model + f.pose.joints[3].model) * .5f;
    const auto shoulders = [&] { return core::Apply(f.trial.report().current->torso->spine.back(), middle); };
    for (int i = 0; i < 85; ++i) Check(f.Frame({}, {}, ArmView::Cab), "sit down");
    Check(!f.trial.report().current->lift && f.anchor.eyes.z - shoulders().z > .36f, "at first he sits as the game has him, and nothing lifts its camera");
    auto was = shoulders();
    for (int i = 0; i < 300; ++i) {
        Check(f.Frame({}, {}, ArmView::Cab), "stay seated");
        Check(core::Length(shoulders() - was) < .015f, "his shoulders come up without a jump");
        was = shoulders();
    }
    const auto& lower = f.trial.report().current->lift->lower;
    Check(std::abs(f.anchor.eyes.z - was.z - ds2::kShouldersUnderEyes) < .02f, "to where a person has them");
    Check(core::Length(lower.hips.move) < .20f, "while he stays on the seat");
    for (std::size_t s = 0; s < 2; ++s) {
        const auto& leg = f.pose.legs->joints[s];
        Check(core::Length(core::Apply(lower.legs[s][2], leg[2]) - leg[2]) < .001f, "with his feet on the pedals");
    }
    for (int i = 0; i < 100; ++i) {
        Check(f.Frame({}, {}, ArmView::OnFoot), "get off");
        Check(core::Length(shoulders() - was) < .03f, "and nothing jumps as he gets off");
        was = shoulders();
    }
}

void BoardGripOriginIsLocalToTheBoard() {
    Fixture f;
    f.anchor.eyes.z = 1.95f;
    const float physical = f.anchor.eyes.z + f.input.grips[1]->position.y;
    for (int i = 0; i < 30; ++i) Check(f.Frame({}, {}, ds2::ArmView::Board), "stand on the board");
    const auto board = f.trial.report().current->grips[1];
    Check(board && board->z < physical - .025f, "the board can keep its own lower hand origin");
    Check(f.Frame({}, {}, ds2::ArmView::Vehicle), "observe the same tracked hand in the independent cab");
    const auto cab = f.trial.report().current->grips[1];
    Check(cab && std::abs(cab->z - physical) < .001f, "the board's hand offset cannot drag the grip down in the cab");
}

void OccupiedHandCannotLatchOntoGun() {
    Fixture f;
    f.Frame({}, f.pistol);
    f.Frame({true, false}, f.pistol);
    f.input.curls[0].grip = 1;
    Check(f.Frame({true, false}, f.pistol) && !f.trial.Supporting() && f.trial.report().current->arms[0],
          "a left hand with native cargo stays tracked and cannot snap to the weapon");
    Check(f.Frame({}, f.pistol) && !f.trial.Supporting(), "a held squeeze cannot re-latch after the hand clears");
    f.input.curls[0].grip = 0;
    f.Frame({}, f.pistol);
    f.input.curls[0].grip = 1;
    Check(f.Frame({}, f.pistol) && f.trial.Supporting(), "a deliberate new free-hand grip takes support");
    f.input.paused = 1;
    Check(f.Frame({}, f.pistol) && !f.trial.Supporting(), "lost left pressure clears support even if the pose is still good");
    f.input.paused = 0;
    Check(f.Frame({}, f.pistol) && !f.trial.Supporting(), "held pressure on recovery cannot retake support");
}

void ANewCloseUsesOwnershipFromItsOwnModelPose() {
    Fixture f;
    f.input.curls[0].grip = 0;
    Check(f.Frame({true, false}, f.pistol) && !f.trial.Supporting(), "observe a real open grip alongside a native interaction");
    f.input.curls[0].grip = 1;
    Check(f.Frame({}, f.pistol) && f.trial.Supporting(),
          "the fresh close can support once its own model pose confirms the hand is free");
    f.input.curls[0].grip = 0;
    f.Frame({}, f.pistol);
    f.input.curls[0].grip = 1;
    Check(f.Frame({true, false}, f.pistol) && !f.trial.Supporting(),
          "a close cannot take a hand that is busy in its own model pose");
    Check(f.Frame({}, f.pistol) && !f.trial.Supporting(), "clearing ownership alone cannot replay that rejected close");
    const auto& trace = f.trial.report();
    Check(trace.support_close && trace.support_block && trace.support_confirm && trace.support_open &&
          trace.support_confirm->tick < trace.support_open->tick && trace.support_open->tick < trace.support_close->tick &&
          trace.support_close->distance == 0.f && trace.support_close->tick == trace.support_block->tick &&
          std::string_view(trace.support_block->reason) == "left hand occupied",
          "the trace preserves the accepted hold and the exact later close that met native ownership");
}

void OpenLeftGripSurvivesASeparateRightTrackingGap() {
    Fixture f;
    const auto right = f.input.grips[1];
    f.Frame({}, f.pistol);
    f.input.grips[1].reset();
    f.Frame({}, f.pistol);  // the left remains tracked, unpaused and genuinely open
    f.input.grips[1] = right;
    f.input.curls[0].grip = 1;
    Check(f.Frame({}, f.pistol) && f.trial.Supporting(), "a valid close can use the known-open left grip as the right returns");
    f.input.curls[0].grip = 0;
    f.Frame({}, f.pistol);
    f.input.grips[1].reset();
    f.input.curls[0].grip = 1;
    f.Frame({}, f.pistol);
    f.input.grips[1] = right;
    Check(f.Frame({}, f.pistol) && !f.trial.Supporting(), "returning right tracking cannot replay a close made without a target");
}

void MissingModelDoesNotPublishAnOldSupportPose() {
    Fixture f;
    f.Frame({}, f.pistol);
    f.input.curls[0].grip = 1;
    Check(f.Frame({}, f.pistol) && f.trial.Supporting(), "confirm a physical support pose");
    f.trial.ModelUnavailable();
    Check(!f.trial.Supporting(), "a missing native model cannot continue sending the aim hold");
    Check(f.Frame({}, f.pistol) && f.trial.Supporting(), "current poses can reestablish the same support");
    f.input.tick += ds2::ArmSampleTrial::kFreshnessMs - 10;
    Check(f.trial.Submit(f.input, f.input.tick) == ds2::ArmPacketReply::Accepted, "a new packet can arrive without a new model");
    Check(f.trial.Refresh(f.input.tick + 11) && !f.trial.Supporting(), "the stale model cannot renew support with a new input alone");
}

void OwnershipBreakDropsTheTwoHandedAimOnTheSamePose() {
    const ds2::Equipment rifle{2, decima::WeaponGrip::LongGun};
    for (int loss = 0; loss != 3; ++loss) {
        Fixture f;
        f.input.grips[0] = core::SupportGrip(*f.input.grips[1], true);
        f.input.grips[0]->position.x += .10f;
        f.Frame({}, rifle);
        f.input.curls[0].grip = 1;
        for (int i = 0; i != 25; ++i) f.Frame({}, rifle);
        const auto barrel = [&](core::Quat q) { return core::Rotate(q, {0, -1, 0}); };
        auto current = f.trial.report().current;
        Check(current && f.trial.Supporting() && current->gun_orientation &&
              core::Length(barrel(*current->gun_orientation) - barrel(f.input.grips[1]->orientation)) > .10f,
              "a displaced support hand changes the rifle's direction");
        if (loss == 1) f.input.paused = 1;
        if (loss == 2) f.input.grips[0].reset();
        f.Frame({loss == 0, false}, rifle);
        current = f.trial.report().current;
        Check(current && !f.trial.Supporting() && current->gun_orientation &&
              core::Length(barrel(*current->gun_orientation) - barrel(f.input.grips[1]->orientation)) < .001f,
              "native ownership, lost pressure and lost pose remove the old two-hand aim immediately");
    }
}

void ATrackingGapDoesNotLeaveAClosedHandOffTheGun() {
    const ds2::Equipment rifle{2, decima::WeaponGrip::LongGun};
    Fixture f;
    f.input.grips[0] = core::SupportGrip(*f.input.grips[1], true);
    f.Frame({}, rifle);
    f.input.curls[0].grip = 1;
    for (int i = 0; i != 25; ++i) f.Frame({}, rifle);
    Check(f.trial.Supporting(), "the closed hand took the fore-end");
    const auto right = f.input.grips[1];
    f.input.grips[1].reset();
    f.Frame({}, rifle);
    Check(!f.trial.Supporting(), "a lost right hand drops the support");
    f.input.grips[1] = right;
    for (int i = 0; i != 25; ++i) f.Frame({}, rifle);
    Check(f.trial.Supporting(), "the left hand never opened, so the support returns with the right hand");
}

// The left controller goes out of sight behind the gun. Its grip cannot be read meanwhile.
void ALostLeftHandTakesTheGunBackWhereItIsSeenAgain() {
    const ds2::Equipment rifle{2, decima::WeaponGrip::LongGun};
    const auto after = [&](int frames, bool held, float grip, float aside, bool other_gun = false) {
        Fixture f;
        f.input.grips[0] = core::SupportGrip(*f.input.grips[1], true);
        f.Frame({}, rifle);
        if (!held) f.input.grips[0]->position.x -= .4f;
        f.input.curls[0].grip = 1;
        for (int i = 0; i != 25; ++i) f.Frame({}, rifle);
        Check(f.trial.Supporting() == held, "the hand closed on the gun, or well beside it");
        f.input.grips[0].reset();
        for (int i = 0; i != frames; ++i) f.Frame({}, other_gun && i > frames / 2 ? ds2::Equipment{3, rifle.grip} : rifle);
        Check(!f.trial.Supporting(), "a hand out of sight does not support");
        f.input.curls[0].grip = grip;
        f.input.grips[0] = core::SupportGrip(*f.input.grips[1], true);
        f.input.grips[0]->position.x -= aside;
        for (int i = 0; i != 5; ++i) f.Frame({}, other_gun ? ds2::Equipment{3, rifle.grip} : rifle);
        return f.trial.Supporting();
    };
    Check(after(1, true, 1, 0) && after(15, true, 1, 0) && after(195, true, 1, .05f), "a hand that comes back closed beside the gun holds it on");
    Check(!after(15, true, .2f, 0), "one that comes back open has let go");
    Check(!after(15, true, 1, .4f), "one that comes back elsewhere has left the gun");
    Check(!after(15, false, 1, 0), "a closed hand that did not hold the gun does not take it by coming back");
    Check(!after(15, true, 1, 0, true), "nor does it take another gun");
    Check(!after(210, true, 1, 0), "after two seconds out of sight it has to close again");
}

void AWaitingBoltKeepsTheHandOffTheGun() {
    const ds2::Equipment rifle{2, decima::WeaponGrip::LongGun};
    const auto close = [&](Fixture& f, float ahead, bool waits) {
        const auto& right = *f.input.grips[1];
        f.trial.WaitForBolt(waits);
        f.input.curls[0].grip = 0;
        f.input.grips[0] = core::SupportGrip(right, true);
        f.input.grips[0]->position = right.position + core::Rotate(right.orientation, {-.05f, -ahead, 0});
        for (int i = 0; i != 5; ++i) f.Frame({}, rifle);
        f.input.curls[0].grip = 1;
        for (int i = 0; i != 25; ++i) f.Frame({}, rifle);
        return f.trial.Supporting();
    };
    Fixture f;
    Check(close(f, .1f, false) && close(f, .3f, false), "a gun that waits for nothing takes the hand at both places");
    Check(!close(f, .1f, true), "beside the receiver a waiting bolt keeps the hand free to pull it");
    f.trial.WaitForBolt(false);
    for (int i = 0; i != 25; ++i) f.Frame({}, rifle);
    Check(f.trial.Supporting(), "the hand that stayed closed holds the gun once the bolt is home");
    Check(close(f, .3f, true), "the fore-end can be held meanwhile");
}

// The palm half up on the bolt, and a pull that weighs: the drawn hand lags behind the real one and stops where the bolt does.
void AHandOnTheBoltIsDrawnAsHeShowedIt() {
    const ds2::Equipment rifle{2, decima::WeaponGrip::LongGun};
    Fixture f;
    f.input.head.reset();
    f.trial.WaitForBolt(true);
    constexpr float half = .70710678f;
    const core::Pose right{{half, 0, 0, half}, {.05f, -.30f, -.25f}};
    f.input.grips[1] = right;
    const auto at = [&](float ahead) { return core::Pose{right.orientation, right.position + core::Rotate(right.orientation, {-.09f, -ahead, -.05f})}; };
    const auto wrist = [&] { return f.trial.report().current->arms[0]->ik.solved_wrist; };
    const auto drawn = [&](const core::Pose& left) {
        const auto arms = ds2::ReachGrips(f.pose, f.anchor, {left, right}, {}, false);
        return arms[0]->ik.solved_wrist;
    };
    f.input.grips[0] = at(.24f);
    for (int i = 0; i != 5; ++i) f.Frame({}, rifle);
    Check(core::Length(wrist() - drawn(*f.input.grips[0])) < .003f, "an open hand is where the controller is");
    f.input.curls[0].grip = 1;
    for (int i = 0; i != 25; ++i) f.Frame({}, rifle);
    Check(!f.trial.Supporting() && core::Length(wrist() - drawn(core::Placed(right, core::BoltHold(0)))) < .003f,
          "closed beside the receiver it is on the bolt, and does not hold the gun");
    const auto palm = core::Rotate(core::BoltHold(0).orientation, {1, 0, 0}), knuckles = core::Rotate(core::BoltHold(0).orientation, {0, -1, 0});
    Check(palm.z < -.9f && knuckles.y < -.9f, "palm up, knuckles ahead");
    const auto fingers_now = [&] { return f.trial.report().current->curls[0]; };
    Check(fingers_now().index > .9f && fingers_now().grip > .9f && fingers_now().thumb > .8f && f.trial.grip_input()[0].index == 0,
          "all the fingers are closed round it, and no trigger is read from that");
    f.input.grips[0] = at(.16f);
    for (int i = 0; i != 20; ++i) f.Frame({}, rifle);
    Check(core::Length(wrist() - drawn(core::Placed(right, core::BoltHold(.02f)))) < .003f, "eight centimetres of his hand are two of the bolt");
    f.input.grips[0] = at(.12f);
    auto last = wrist();
    for (int i = 0; i != 20; ++i) {
        f.Frame({}, rifle);
        Check(core::Length(wrist() - last) < .035f, "it goes back with the click, but does not jump there");
        last = wrist();
    }
    f.input.grips[0] = at(-.05f);
    for (int i = 0; i != 20; ++i) f.Frame({}, rifle);
    Check(core::Length(wrist() - drawn(core::Placed(right, core::BoltHold(.09f)))) < .003f && core::Length(wrist() - last) < .003f,
          "and it stops with the bolt, however far he pulls");
    f.input.curls[0].grip = 0;
    float open = 1;
    for (int i = 0; i != 20; ++i) {
        f.Frame({}, rifle);
        Check(fingers_now().index <= open && fingers_now().index > open - .3f, "the fingers open over several frames");
        open = fingers_now().index;
    }
    Check(open < .05f, "all the way");
    Check(core::Length(wrist() - drawn(*f.input.grips[0])) < .003f, "an open hand is his own again");
}

// Before the hand is on it, the index finger closes with the grip and not after it.
void FingersCloseOnTheBoltWithTheGrip() {
    Fixture f;
    const ds2::Equipment rifle{2, decima::WeaponGrip::LongGun};
    f.input.head.reset();
    f.trial.WaitForBolt(true);
    const auto& right = *f.input.grips[1];
    f.input.grips[0] = core::SupportGrip(right, true);
    f.input.grips[0]->position = right.position + core::Rotate(right.orientation, {-.09f, -.18f, -.05f});
    f.input.curls[0] = {0, .4f, 0};
    for (int i = 0; i != 40; ++i) f.Frame({}, rifle);
    const auto half = f.trial.report().current->curls[0];
    Check(half.index > .4f && half.index < .55f && half.thumb > .35f, "half a grip is half a hand");
    f.trial.WaitForBolt(false);
    for (int i = 0; i != 40; ++i) f.Frame({}, rifle);
    Check(f.trial.report().current->curls[0].index < .05f, "with no bolt to pull the finger is the player's");
}

// A heavy gun lies along the thumb of the right hand and has its own support point.
void AHeavyGunIsSteeredFromWhereHeHeldIt() {
    const ds2::Equipment heavy{2, decima::WeaponGrip::LongGun, false, 140, true, true};
    const auto barrel = [](core::Quat q) { return core::Rotate(q, {0, 0, -1}); };
    const auto held = [&](Fixture& f, const ds2::Equipment& gun) {
        f.input.head.reset();
        f.input.grips[1] = core::Pose{{}, {.2f, -.40f, .05f}};
        f.input.grips[0] = core::Placed(*f.input.grips[1], core::kHeavyGunHold);
        for (int i = 0; i != 5; ++i) f.Frame({}, gun);
        f.input.curls[0].grip = 1;
        for (int i = 0; i != 40; ++i) f.Frame({}, gun);
        return f.trial.Supporting();
    };
    Fixture f, other;
    Check(held(f, heavy), "the hand takes the gun where he held it");
    Check(!held(other, {2, decima::WeaponGrip::LongGun, false, 19, true}), "and no rifle there");
    const auto right = *f.input.grips[1];
    Check(core::Dot(barrel(*f.trial.report().current->gun_orientation), barrel(right.orientation)) > .9995f, "closing it does not move the aim");
    const auto before = f.input.grips[0]->position - right.position;
    for (const core::Vec3 step : {core::Vec3{.20f, 0, 0}, {-.40f, .15f, 0}}) {
        f.input.grips[0]->position = f.input.grips[0]->position + step;
        for (int i = 0; i != 40; ++i) f.Frame({}, heavy);
        const auto after = f.input.grips[0]->position - right.position;
        const auto turn = core::RotationBetween(before * (1 / core::Length(before)), after * (1 / core::Length(after)));
        Check(f.trial.Supporting() && core::Dot(barrel(*f.trial.report().current->gun_orientation),
                                                core::Rotate(turn, barrel(right.orientation))) > .9995f,
              "the barrel turns by the whole angle between the hands");
    }
    Fixture below;
    below.input.head.reset();
    below.input.grips[1] = core::Pose{{}, {.2f, -.40f, .05f}};
    below.input.grips[0] = core::SupportGrip(*below.input.grips[1], true);
    for (int i = 0; i != 5; ++i) below.Frame({}, heavy);
    below.input.curls[0].grip = 1;
    for (int i = 0; i != 10; ++i) below.Frame({}, heavy);
    Check(!below.trial.Supporting(), "under the fist, where a rifle has its fore-end, there is nothing to hold");
}

void FingersCloseRoundAMagazine() {
    Fixture f;
    f.input.curls[0] = {0, 1, 0};  // the grip alone, as a controller reports it: the index finger would point
    f.input.magazine = true;
    for (int i = 0; i != 60; ++i) f.Frame();
    const auto& [index, grip, thumb, ring, little] = f.trial.report().current->curls[0];
    Check(index > .6f && thumb > .6f && grip > .6f && grip < .9f, "all of them lie round it");
    Check(f.trial.grip_input()[0].index == 0, "and no trigger is read from that");
    f.input.magazine = false;
    for (int i = 0; i != 60; ++i) f.Frame();
    Check(f.trial.report().current->curls[0].index < .05f, "the finger is his again after it");
}

void MountedMagazineMovesOnlyTheDrawnWrist(std::uint16_t model) {
    Fixture f;
    const bool pistol = magazine_models::Pistol(model);
    const ds2::Equipment gun{1, pistol ? decima::WeaponGrip::Pistol : decima::WeaponGrip::LongGun, false, model, true};
    const core::Pose room{core::FromAxes(f.anchor.right, f.anchor.up, f.anchor.back), f.anchor.eyes};
    const core::Pose right{{.70710678f, 0, 0, .70710678f}, {.08f, -.2f, -.32f}};
    f.input.grips[1] = right;
    f.input.grips[0] = core::Pose{{}, {-.22f, -.65f, -.12f}};
    f.Frame({}, gun);
    f.input.magazine = true;
    f.input.curls[0].grip = 1;
    f.Frame({}, gun);
    auto hand = core::MagazineMotion::Contact{{}, true}.DrawGrip(!pistol, right);
    if (magazine_models::Rear(model)) hand.position = hand.position + core::Rotate(right.orientation, {0, .24f, 0});
    f.input.grips[0] = hand;
    for (int i = 0; i < 30; ++i) f.Frame({}, gun);
    const auto before = *f.trial.report().current;
    Check(before.arms[0] && before.arms[1] && before.grips[0], "both wrists available to compare");
    const auto spare = core::Placed(room, hand);
    auto seat = spare;
    seat.position.z += .06f;
    for (int i = 0; i < 20; ++i) {
        f.input.tick += 10;
        Check(f.trial.Submit(f.input, f.input.tick) == ds2::ArmPacketReply::Accepted, "hold the same grip at the stop");
        const core::MagazineReading reading{1, f.input.tick, seat, spare};
        Check(f.trial.Observe(f.pose, f.anchor, {}, f.input.tick, gun, ds2::ArmView::OnFoot, {}, {}, reading), "solve the fitted grip");
    }
    const auto& after = *f.trial.report().current;
    Check(after.arms[0] && after.arms[1] && after.arms[0]->ik.solved_wrist.z > before.arms[0]->ik.solved_wrist.z + .04f,
          "the wrist carrying the spare follows the measured mount");
    Check(after.grips[0] && f.trial.grips()[0] &&
          core::Length(after.arms[1]->ik.solved_wrist - before.arms[1]->ik.solved_wrist) < .001f &&
          core::Length(f.trial.grips()[0]->position - hand.position) == 0 &&
          core::Length(*after.grips[0] - *before.grips[0]) < .001f, "the aiming wrist, input and gesture palm stay put");
    f.input.grips[0].reset();
    f.input.tick += 10;
    Check(f.trial.Submit(f.input, f.input.tick) == ds2::ArmPacketReply::Accepted, "lost hand between evaluations");
    f.input.grips[0] = hand;
    f.input.tick += 10;
    Check(f.trial.Submit(f.input, f.input.tick) == ds2::ArmPacketReply::Accepted, "hand returns still closed");
    const core::MagazineReading fresh{1, f.input.tick, seat, spare};
    Check(f.trial.Observe(f.pose, f.anchor, {}, f.input.tick, gun, ds2::ArmView::OnFoot, {}, {}, fresh), "observe the returning hand");
    const auto& back = f.trial.report().current->arms[0];
    Check(back && core::Length(back->ik.solved_wrist - before.arms[0]->ik.solved_wrist) < .001f,
          "a single fresh reading cannot reapply a fit from before tracking loss");
    auto other = gun;
    other.entity = 2;
    Check(!f.trial.LeavesMagazineGun(gun) && f.trial.LeavesMagazineGun(other) && f.trial.LeavesMagazineGun({}),
          "putting the gun away or switching to a second copy retires the old socket");
    auto changed = gun;
    changed.heavy = true;
    Check(!changed.CanFitMagazine() && f.trial.LeavesMagazineGun(changed), "a heavy grip learned on the same entity retires the socket");
    changed = gun;
    changed.grenade_launcher = true;
    Check(!changed.CanFitMagazine() && f.trial.LeavesMagazineGun(changed), "a launcher cannot reuse a magazine mount");
    changed = gun;
    changed.grip = decima::WeaponGrip::Other;
    Check(!changed.CanFitMagazine() && f.trial.LeavesMagazineGun(changed), "another item has no fitted magazine");
    for (int i = 0; i < 16; ++i) {
        f.input.tick += 10;
        const core::MagazineReading reading{1, f.input.tick, seat, spare};
        Check(f.trial.Submit(f.input, f.input.tick) == ds2::ArmPacketReply::Accepted &&
              f.trial.Observe(f.pose, f.anchor, {}, f.input.tick, i == 15 ? other : gun, ds2::ArmView::OnFoot, {}, {}, reading),
              "recover the same gun, then change to an identical model");
        const auto& wrist = f.trial.report().current->arms[0];
        if (i == 14) Check(wrist && wrist->ik.solved_wrist.z > before.arms[0]->ik.solved_wrist.z + .04f, "the same gun fits again");
        if (i == 15) Check(wrist && core::Length(wrist->ik.solved_wrist - before.arms[0]->ik.solved_wrist) < .001f,
                           "a new gun does not inherit the fitted wrist even if the old reading returns");
    }
}

void ALongGunTakesTheHandFartherAlongTheBarrel() {
    for (const auto kind : {decima::WeaponGrip::LongGun, decima::WeaponGrip::Pistol}) {
        const bool long_gun = kind == decima::WeaponGrip::LongGun;
        Fixture f;
        f.input.grips[0] = core::SupportGrip(*f.input.grips[1], long_gun);
        f.input.grips[0]->position = f.input.grips[0]->position + core::Rotate(f.input.grips[1]->orientation, {0, -.3f, 0});
        f.Frame({}, {2, kind});
        f.input.curls[0].grip = 1;
        for (int i = 0; i != 25; ++i) f.Frame({}, {2, kind});
        Check(f.trial.Supporting() == long_gun, "30 cm beyond the fore-end grips a long gun and never a pistol");
    }
}

// Launcher 66 of run S086 gives no place for the left hand, which then hung open 10 cm beside it.
void ALauncherWithoutAKnownPlaceLeavesTheHandAtItsController() {
    Fixture f;
    const ds2::Equipment launcher{2, decima::WeaponGrip::LongGun, true, 66, true};
    f.input.head.reset();
    constexpr float half = .70710678f;
    const auto right = core::Pose{{half, 0, 0, half}, {.2f, -.24f, -.36f}};
    f.input.grips[1] = right;
    f.input.grips[0] = right;
    f.input.grips[0]->position = right.position + core::Rotate(right.orientation, {-.04f, -.30f, 0});
    Check(f.Frame({}, launcher), "observe the launcher with open hands");
    f.input.curls[0].grip = 1;
    f.input.grips[0]->position.x -= .08f;
    for (int i = 0; i != 25; ++i) Check(f.Frame({}, launcher), "observe the supported launcher");
    const auto first = *f.trial.report().current;
    const auto expected = ds2::ReachGrips(f.pose, f.anchor, f.input.grips, {}, true);
    Check(f.trial.Supporting() && first.arms[0] && expected[0] &&
          core::Length(first.arms[0]->ik.solved_wrist - expected[0]->ik.solved_wrist) < .002f,
          "the closed hand steadies the launcher and is drawn where the player holds it");
    Check(first.own[0] == 1, "with the player's own fingers");
    const auto barrel = [](core::Quat q) { return core::Rotate(q, {0, -1, 0}); };
    Check(first.gun_orientation && core::Dot(barrel(*first.gun_orientation), barrel(right.orientation)) > .999f,
          "closing or moving the support grip does not pull the launcher off aim");
    // Both hands turn together about the shooting hand, as when the arms carry a real launcher.
    const auto span = f.input.grips[0]->position - right.position;
    for (const auto angle : {-.8f, .8f}) {
        const core::Quat turn{0, std::sin(angle / 2), 0, std::cos(angle / 2)};
        f.input.grips[1]->orientation = core::Multiply(turn, right.orientation);
        f.input.grips[0]->position = right.position + core::Rotate(turn, span);
        for (int i = 0; i != 40; ++i) Check(f.Frame({}, launcher), "aim the supported launcher");
        const auto posed = f.trial.report().current->gun_orientation;
        Check(f.trial.Supporting() && posed && core::Dot(barrel(*posed), barrel(f.input.grips[1]->orientation)) > .999f,
              "the supported launcher can still aim in either direction");
    }
}

// On 2026-12-21 the launcher was held by one wrist even with both hands on it, and was next to impossible to aim.
void BothHandsSteadyTheLauncher() {
    const ds2::Equipment launcher{2, decima::WeaponGrip::LongGun, true};
    constexpr float half = .70710678f;
    const auto barrel = [](core::Quat q) { return core::Rotate(q, {0, -1, 0}); };
    const auto degrees = [](core::Vec3 a, core::Vec3 b) { return std::acos(std::clamp(core::Dot(a, b), -1.f, 1.f)) * 57.29578f; };
    const core::Pose right{{half, 0, 0, half}, {.2f, -.24f, -.36f}};
    // On the handle, short of it, past it, and above it: wherever inside the region the hand closed.
    for (const core::Vec3 closed : {core::Vec3{-.10f, -.30f, 0}, {-.06f, -.22f, .03f}, {-.14f, -.42f, 0}, {-.05f, -.30f, -.08f}}) {
        Fixture f;
        f.input.head.reset();
        f.input.grips[1] = right;
        f.input.grips[0] = core::Pose{right.orientation, right.position + core::Rotate(right.orientation, closed)};
        Check(f.Frame({}, launcher), "observe the launcher with open hands");
        f.input.curls[0].grip = 1;
        const auto gun = [&](int frames) {
            for (int i = 0; i != frames; ++i) Check(f.Frame({}, launcher), "observe the supported launcher");
            return barrel(*f.trial.report().current->gun_orientation);
        };
        Check(degrees(gun(40), barrel(right.orientation)) < .5f && f.trial.Supporting(), "closing the left hand does not move the aim");
        // A wrist that shakes 6 degrees while the hands stay where they are.
        for (const float shake : {-.105f, .105f}) {
            f.input.grips[1]->orientation = core::Multiply({0, std::sin(shake / 2), 0, std::cos(shake / 2)}, right.orientation);
            Check(degrees(gun(40), barrel(right.orientation)) < 2.f, "the left hand takes two thirds or more of a wrist's shake out of the aim");
        }
        f.input.grips[1]->orientation = right.orientation;
        gun(40);
        // Raising the left hand raises the barrel by the angle between the hands.
        const auto before = f.input.grips[0]->position - right.position;
        f.input.grips[0]->position.y += .06f;
        const auto after = f.input.grips[0]->position - right.position;
        const auto raised = gun(40);
        const auto moved = degrees(before * (1 / core::Length(before)), after * (1 / core::Length(after)));
        const auto part = degrees(raised, barrel(right.orientation)) / moved;
        Check(raised.y > .05f && part > .66f && part < 1.02f, "the left hand steers the barrel, never by more than it moved");
        // Letting go hands the aim back to the right hand without a jump.
        f.input.curls[0].grip = 0;
        auto last = raised;
        for (int i = 0; i != 60; ++i) {
            const auto now = gun(1);
            Check(degrees(now, last) < 2.5f, "no jump when the left hand opens");
            last = now;
        }
        Check(degrees(last, barrel(right.orientation)) < .5f && !f.trial.Supporting(), "and the right hand aims alone");
        // A second hold starts from the new place of the hand, not from the first.
        f.input.curls[0].grip = 1;
        Check(degrees(gun(40), barrel(right.orientation)) < .5f, "a new hold does not remember the old one");
    }
}

void AHandBehindTheLauncherCannotTurnItAround() {
    Fixture f;
    const ds2::Equipment launcher{2, decima::WeaponGrip::LongGun, true};
    constexpr float half = .70710678f;
    const auto barrel = [](core::Quat q) { return core::Rotate(q, {0, -1, 0}); };
    const core::Pose right{{half, 0, 0, half}, {.2f, -.24f, -.36f}};
    f.input.head.reset();
    f.input.grips = {core::Pose{right.orientation, right.position + core::Rotate(right.orientation, {-.10f, -.30f, 0})}, right};
    Check(f.Frame({}, launcher), "observe the launcher with open hands");
    f.input.curls[0].grip = 1;
    for (int i = 0; i != 40; ++i) Check(f.Frame({}, launcher), "hold it with both hands");
    auto last = barrel(*f.trial.report().current->gun_orientation);
    // The closed left hand comes all the way back past the right one.
    for (float forward = .30f; forward > -.20f; forward -= .01f) {
        f.input.grips[0]->position = right.position + core::Rotate(right.orientation, {-.10f, -forward, 0});
        Check(f.Frame({}, launcher), "the hand moves back");
        const auto now = barrel(*f.trial.report().current->gun_orientation);
        Check(core::Dot(now, last) > .995f && core::Dot(now, barrel(right.orientation)) > .7f, "the barrel never swings round");
        last = now;
    }
    for (int i = 0; i != 40; ++i) f.Frame({}, launcher);
    Check(core::Dot(barrel(*f.trial.report().current->gun_orientation), barrel(right.orientation)) > .999f,
          "with the hands together the shooting hand aims alone");
}

void ATrackingGapKeepsTheLaunchersAim() {
    Fixture f;
    const ds2::Equipment launcher{2, decima::WeaponGrip::LongGun, true};
    constexpr float half = .70710678f;
    const auto barrel = [](core::Quat q) { return core::Rotate(q, {0, -1, 0}); };
    const core::Pose right{{half, 0, 0, half}, {.2f, -.24f, -.36f}};
    f.input.head.reset();
    f.input.grips = {core::Pose{right.orientation, right.position + core::Rotate(right.orientation, {-.08f, -.26f, .02f})}, right};
    Check(f.Frame({}, launcher), "observe the launcher with open hands");
    f.input.curls[0].grip = 1;
    for (int i = 0; i != 40; ++i) Check(f.Frame({}, launcher), "hold it with both hands");
    f.input.grips[1].reset();
    for (int i = 0; i != 3; ++i) f.Frame({}, launcher);
    f.input.grips[1] = right;
    for (int i = 0; i != 40; ++i) {
        Check(f.Frame({}, launcher), "the right hand is tracked again");
        Check(core::Dot(barrel(*f.trial.report().current->gun_orientation), barrel(right.orientation)) > .9995f,
              "a short gap does not leave an angle behind");
    }
    Check(f.trial.Supporting(), "and the hand that never opened still holds the handle");
}

// On foot, a grip close to the physical floor should reach cargo at ground level.
void AHandAtHisFloorIsAtTheGround() {
    Fixture f;
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_floor_reach.inl"
#else
    constexpr float kView = 1.8f, kEyes = 1.55f, kHand = .03f;
#endif
    constexpr float gap = kView - kEyes;
    f.anchor.eyes.z = kView;
    const auto height = [&](float hand, std::optional<float> floor, ds2::ArmView view = ds2::ArmView::OnFoot) {
        f.input.grips[1] = core::Pose{{}, {.2f, hand - kEyes, -.36f}};
        f.input.floor = floor;
        Check(f.Frame({}, {}, view) && f.trial.report().current->grips[1], "pose the hand");
        return f.trial.report().current->grips[1]->z;
    };
    Check(std::abs(height(kHand, {}) - (kHand + gap)) < .001f, "without a floor it stops above the ground");
    const float low = height(kHand, kEyes);
    Check(low > kHand && low < kHand + .08f, "with one it comes down to a case on the ground");
    Check(std::abs(height(1.2f, kEyes) - (1.2f + gap)) < .001f, "a hand at work in front of him stays where it is");
    Check(std::abs(height(kHand, kEyes, ds2::ArmView::Vehicle) - (kHand + gap)) < .001f, "and a seat has no ground under it");
    Check(f.trial.right_input()->position.y == kHand - kEyes, "what the gestures read is never changed");
}

// Run S087, trial 003: held before the breast, the launcher with four tubes went through the player's face.
void ALauncherGoesBesideTheHeadWithBothHands() {
    Fixture f;
    const ds2::Equipment four{2, decima::WeaponGrip::LongGun, false, 68}, rifle{3, decima::WeaponGrip::LongGun, false, 19};
    const core::Quat level{.7071068f, 0, 0, .7071068f};
    f.input.grips = {core::Pose{level, {-.10f, -.36f, -.35f}}, core::Pose{level, {.08f, -.36f, -.10f}}};
    const auto wrist = [&](const ds2::Equipment& gun) {
        for (int i = 0; i < 60; ++i) Check(f.Frame({}, gun), "the arms are solved with a long gun");
        return f.trial.report().current->arms[1]->ik.solved_wrist;
    };
    const auto with_rifle = wrist(rifle);
    Check(core::Length(f.trial.report().current->gun_aside) < .0001f, "a rifle stays in the hand");
    const auto moved = wrist(four) - with_rifle;
    const auto& now = *f.trial.report().current;
    Check(moved.x > .09f && std::abs(moved.y) < .01f && std::abs(moved.z) < .01f, "the launcher is drawn beside the head");
    Check(core::Length(now.gun_aside - core::Vec3{.152f, 0, 0}) < .002f, "and the aim is told where it is");
    Check(core::Length(*now.grips[1] - (f.anchor.eyes + core::Vec3{.08f, .10f, -.36f})) < .001f, "the controller stays where it is");
}

}  // namespace

int main(int argc, char** argv) {
    ALauncherGoesBesideTheHeadWithBothHands();
    if (argc > 1 && std::string_view(argv[1]) == "holding") {
        OccupiedHandCannotLatchOntoGun();
        return 0;
    }
    LightAimDamping();
    ABriefNativeFingerGapKeepsTheTrackedWrist();
    AHandAtHisFloorIsAtTheGround();
    HeadLossStopsBody();
    TheDriverGrowsOutOfTheSeat();
    BoardGripOriginIsLocalToTheBoard();
    MountingEasesTheTrunk();
    OccupiedHandCannotLatchOntoGun();
    ANewCloseUsesOwnershipFromItsOwnModelPose();
    OpenLeftGripSurvivesASeparateRightTrackingGap();
    MissingModelDoesNotPublishAnOldSupportPose();
    OwnershipBreakDropsTheTwoHandedAimOnTheSamePose();
    ATrackingGapDoesNotLeaveAClosedHandOffTheGun();
    ALostLeftHandTakesTheGunBackWhereItIsSeenAgain();
    AWaitingBoltKeepsTheHandOffTheGun();
    AHandOnTheBoltIsDrawnAsHeShowedIt();
    FingersCloseOnTheBoltWithTheGrip();
    AHeavyGunIsSteeredFromWhereHeHeldIt();
    FingersCloseRoundAMagazine();
    for (const auto model : magazine_models::ids) MountedMagazineMovesOnlyTheDrawnWrist(model);
    ALongGunTakesTheHandFartherAlongTheBarrel();
    ALauncherWithoutAKnownPlaceLeavesTheHandAtItsController();
    BothHandsSteadyTheLauncher();
    AHandBehindTheLauncherCannotTurnItAround();
    ATrackingGapKeepsTheLaunchersAim();
}
