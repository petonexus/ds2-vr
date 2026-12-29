// A long gun in two hands, as the arms are given them: the controllers, the game's own pose of both hands and the posed answer.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "core/support_grip.h"
#include "ds2/arm_sample_trial.h"
#include "ds2/support_hold.h"

namespace {

using core::Vec3;

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "two hands: %s\n", why.c_str());
    std::exit(1);
}

core::Quat About(Vec3 axis, float degrees) {
    const float half = degrees * 3.14159265f / 360;
    return {axis.x * std::sin(half), axis.y * std::sin(half), axis.z * std::sin(half), std::cos(half)};
}

float Degrees(core::Quat a, core::Quat b) {
    return 2 * std::acos(std::min(1.f, std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w))) * 57.29578f;
}

const ds2::ArmAnchor kAnchor{{0, .1f, 1.6f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};

// A controller's grip in the model, and the wrist and the knuckles of the hand that ReachGrips closes around it.
void Close(decima::ArmPoseSample& pose, std::size_t side, const core::Pose& grip) {
    const auto model = [&](Vec3 v) { return kAnchor.right * v.x + kAnchor.up * v.y + kAnchor.back * v.z; };
    const auto axis = [&](Vec3 v) { return model(core::Rotate(grip.orientation, v)); };
    const auto fingers = axis({0, -1, 0}), thumb = axis({0, 0, -1}), facing = axis({side == 0 ? 1.f : -1.f, 0, 0});
    const auto wrist = kAnchor.eyes + model(grip.position) - fingers * .08f - facing * .03f;
    pose.joints[side * 3 + 2].model = wrist;
    pose.hands[side] = decima::ArmPoseSample::Hand{wrist + fingers * .09f + thumb * .03f, wrist + fingers * .10f,
                                                   wrist + fingers * .08f - thumb * .04f, {}};
}

struct Gun {
    const char* what;
    std::uint16_t id;
    bool launcher;
    core::Pose hold;  // of the left hand, in the axes of the right grip
};
const Gun kGuns[]{
    {"a rifle", 12, false, {About({0, 1, 0}, 90), {.01f, -.33f, -.05f}}},
    {"a box magazine", 46, false, {About({0, 1, 0}, 70), {-.05f, -.24f, .06f}}},
    {"a launcher's handle", 61, true, {About({0, 0, 1}, 12), {-.09f, -.36f, -.02f}}},
    {"a handle over the barrel", 140, false, {About({0, 1, 0}, -20), {-.12f, -.30f, -.11f}}},
};

struct Fixture {
    decima::ArmPoseSample pose{{123, 16, {1, 2, 3, 6, 7, 8}}, {}};
    ds2::ArmSampleTrial trial;
    ds2::ArmPacket input{};
    ds2::Equipment weapon;
    unsigned step = 10;
    const core::Pose right{About({1, 0, 0}, 90), {.03f, -.30f, -.05f}};  // both hands within the reach of these arms

    explicit Fixture(const Gun& gun, unsigned step_ms = 10) : weapon{gun.id, decima::WeaponGrip::LongGun, gun.launcher, gun.id}, step(step_ms) {
        for (int side = 0; side != 2; ++side) {
            const float x = side ? .18f : -.18f;
            pose.joints[side * 3].model = {x, 0, 1.30f};
            pose.joints[side * 3 + 1].model = {x, 0, 1.02f};
        }
        Apart();
        Check(trial.Begin(1000, 5, 60'000), "start a pose lease");
        input.id = trial.id();
        input.tick = 1000;
        input.grips = {core::SupportGrip(right, true, gun.launcher), right};
    }
    // The game's own hands, somewhere else in the room than the player's and turned otherwise.
    void Hold(const core::Pose& hold) {
        const core::Pose at{core::Multiply(About({0, 1, 0}, 25), About({1, 0, 0}, 80)), {.15f, -.35f, -.25f}};
        Close(pose, 1, at);
        Close(pose, 0, core::Placed(at, hold));
    }
    void Apart() {
        Close(pose, 1, {{}, {.2f, -.6f, -.1f}});
        Close(pose, 0, {{}, {-.2f, -.6f, -.1f}});
    }
    const ds2::ArmTrialFrame& Frame() {
        input.tick += step;
        Check(trial.Submit(input, input.tick) == ds2::ArmPacketReply::Accepted, "accept a newer controller packet");
        Check(trial.Observe(pose, kAnchor, {}, input.tick, weapon), "pose the arms");
        return *trial.report().current;
    }
    const ds2::ArmTrialFrame& For(unsigned ms) {
        for (unsigned passed = 0; passed + step < ms; passed += step) Frame();
        return Frame();
    }
    // Where the posed left hand is from the posed right one, as HoldOf reads any pose.
    core::Pose Posed() {
        auto posed = pose;
        const auto& arms = trial.report().current->arms;
        for (std::size_t side = 0; side < 2; ++side) {
            const auto& move = arms[side]->ik.hand;
            auto& hand = *posed.hands[side];
            posed.joints[side * 3 + 2].model = core::Apply(move, posed.joints[side * 3 + 2].model);
            for (auto* knuckle : {&hand.index, &hand.middle, &hand.little}) *knuckle = core::Apply(move, *knuckle);
        }
        const auto hold = ds2::HoldOf(posed);
        Check(hold.has_value(), "two posed hands have a hold");
        return *hold;
    }
};

}  // namespace
