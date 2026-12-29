// The player's body in the game's own standing, steps and crouch, for the tests of what the mod draws in its place.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "decima/arm_pose.h"

namespace {

using core::Vec3;

// S044/005-bodymarks: the game's body standing ("front") and in its own crouch ("bend").
decima::ArmPoseSample Recorded(bool crouched) {
    decima::ArmPoseSample p{{123, 80, {37, 38, 39, 7, 8, 9}}, {}};
    p.map.clavicles = {36, 6};
    const auto put = [&](std::array<Vec3, 6> joints, std::array<Vec3, 2> sockets, std::array<Vec3, 4> spine) {
        for (std::size_t i = 0; i < 6; ++i) p.joints[i].model = p.joints[i].from_local = joints[i];
        p.sockets = {sockets[0], sockets[1]};
        p.spine = spine;
    };
    if (crouched) {
        put({Vec3{-.132814f, .270298f, .793787f}, {-.288641f, .265589f, .556938f}, {-.21057f, .457884f, .432451f},
             {.212951f, .099143f, .842961f}, {.352325f, -.038826f, .63836f}, {.355415f, .181788f, .538745f}},
            {Vec3{.055551f, .264303f, .827696f}, {.090815f, .246311f, .833416f}},
            {Vec3{.000192f, .007264f, .510248f}, {.003984f, .035589f, .574148f}, {.011018f, .07039f, .634476f}, {.019879f, .107213f, .693345f}});
    } else {
        put({Vec3{-.116134f, .236772f, 1.28477f}, {-.264298f, .206159f, 1.044482f}, {-.151377f, .345314f, .882374f},
             {.214181f, .033583f, 1.311358f}, {.337662f, -.0823f, 1.083326f}, {.356281f, .133778f, .976918f}},
            {Vec3{.072248f, .213206f, 1.309746f}, {.105484f, .191215f, 1.313176f}},
            {Vec3{-.01564f, -.006143f, .975051f}, {-.006984f, .016003f, 1.040889f}, {.002393f, .039641f, 1.106106f}, {.015602f, .069139f, 1.168198f}});
    }
    for (std::size_t s = 0; s < 2; ++s) {
        const auto w = p.joints[3 * s + 2].model;
        p.hands[s] = decima::ArmPoseSample::Hand{w + Vec3{.02f, .09f, -.03f}, w + Vec3{0, .09f, -.05f}, w + Vec3{-.02f, .07f, -.06f}, {}};
    }
    return p;
}

struct Gait {
    std::string name;
    decima::ArmPoseSample pose;
    float under_standing;  // how far the game takes the eyes down with it
};

// The rest of the walk goes by those two and by what docs/hooks says of it: the hips lose up to 11 cm, and the feet go where a step
// or a slope puts them. No leg was recorded, so these are a person's: 43 cm, 42 cm and hips 18 cm wide.
Gait Step(std::string name, bool crouched, Vec3 hips, Vec3 left, Vec3 right) {
    Gait gait{std::move(name), Recorded(crouched), crouched ? .37f : 0.f};
    auto& pose = gait.pose;
    for (auto& joint : pose.joints) joint.model = joint.model + hips, joint.from_local = joint.model;
    for (auto& hand : pose.hands) for (auto* at : {&hand->index, &hand->middle, &hand->little}) *at = *at + hips;
    for (auto& socket : pose.sockets) socket = *socket + hips;
    for (auto& joint : *pose.spine) joint = joint + hips;
    decima::ArmPoseSample::Legs legs{pose.spine->front() - Vec3{0, .004f, .03f}, {}};
    for (std::size_t s = 0; s < 2; ++s) {
        const auto ankle = s ? right : left, hip = legs.hips + Vec3{s ? .09f : -.09f, 0, -.04f};
        const float thigh = .43f, shin = .42f, span = std::min(core::Length(ankle - hip), (thigh + shin) * .998f);
        const auto line = (ankle - hip) * (1 / core::Length(ankle - hip));
        const float along = (thigh * thigh - shin * shin + span * span) / (2 * span);
        const auto ahead = Vec3{0, 1, 0} - line * line.y;
        legs.joints[s] = {hip, hip + line * along + ahead * (std::sqrt(thigh * thigh - along * along) / core::Length(ahead)), hip + line * span};
    }
    pose.legs = legs;
    return gait;
}
const std::array kGaits{Step("standing", false, {}, {-.11f, .02f, .09f}, {.11f, -.06f, .09f}),
                        Step("a long step", false, {.01f, .02f, -.05f}, {-.09f, .33f, .10f}, {.09f, -.34f, .16f}),
                        Step("one foot passing", false, {-.02f, .02f, -.02f}, {-.08f, -.02f, .09f}, {.09f, .02f, .22f}),
                        Step("running, in the air", false, {0, .06f, -.07f}, {-.08f, .38f, .22f}, {.08f, -.40f, .48f}),
                        Step("running, landing", false, {.02f, .05f, -.11f}, {-.07f, .12f, .09f}, {.08f, -.35f, .52f}),
                        Step("25 degrees up", false, {0, .06f, -.07f}, {-.10f, .18f, .17f}, {.10f, -.16f, .02f}),
                        Step("25 degrees down", false, {0, -.04f, -.06f}, {-.10f, .18f, .01f}, {.10f, -.14f, .15f}),
                        Step("20 degrees across", false, {0, 0, -.04f}, {-.12f, .02f, .05f}, {.12f, -.04f, .13f}),
                        Step("feet on a wall, on a rope", false, {0, -.10f, -.08f}, {-.12f, .52f, .45f}, {.12f, .44f, .28f}),
                        Step("crouched with the stick", true, {}, {-.14f, .16f, .09f}, {.13f, -.12f, .12f})};

}  // namespace
