#include "ds2/body_lift.h"

#include <algorithm>
#include <atomic>
#include <cmath>

#include "core/stance.h"

namespace ds2 {
namespace {

using core::Vec3;

std::atomic<float> g_camera_lift = 0;

// Of the game's own body, standing: how high an upright trunk brings the middle of the shoulder joints, and how far the hip
// joints are over the ankles.
constexpr float kNativeShoulders = 1.354f, kNativeLegs = .84f, kNativeHips = 1.0f;
constexpr float kLegShare = .6f;  // of the missing height. Seen from above a longer leg hides behind itself, a longer waist does not

// How many times its own length a leg is drawn. Under hips that stand as high as this body does the leg grows with the distance
// that it has to span, so the knee keeps the bend that the animation gives it in every part of a step. As the player goes down the
// leg stops at a little less than its length and the knee bends, softly: a knee that is nearly straight would fly to and fro as the
// hips move by a centimetre.
float Grown(float native_span, float span, float length, float longer) noexcept {
    constexpr float kSoft = .02f, kStraight = .998f;
    const float least = longer * .94f, most = longer * 1.06f;
    const float with_the_hips = least + kSoft * std::log1p(std::exp(std::min((span / std::max(native_span, .05f) - least) / kSoft, 40.f)));
    return std::max(std::min(with_the_hips, most), span / (length * kStraight));
}

// The hip goes along with the hips and the ankle stays, but for a step on a wall. The knee bends that `way`.
bool Leg(const std::array<Vec3, 3>& native, Vec3 lift, Vec3 way, float longer, const std::optional<WallStep>& step,
         std::array<core::RigidMove, 3>& moves) noexcept {
    const auto& [hip, knee, ankle] = native;
    const auto from = hip + lift, to = step ? ankle + (step->ankle - ankle) * step->part : ankle;
    const float length = core::Length(knee - hip) + core::Length(ankle - knee);
    if (!(length > .1f)) return false;
    float grown = Grown(core::Length(ankle - hip), core::Length(to - from), length, longer);
    if (step) grown = std::max(grown + (longer - grown) * step->part, core::Length(to - from) / (length * .998f));
    const auto side = step ? way + (step->knee - way) * step->part : way;
    const auto pole = from + (to - from) * .5f + side;
    const auto solved = core::SolveArmIk({from, from + (knee - hip) * grown, from + (ankle - hip) * grown, to, pole, false, {}, {}});
    if (solved.status == core::ArmIkStatus::Degenerate) return false;
    moves = {core::RigidMove{solved.upper.rotation, hip, lift},
             core::RigidMove{solved.forearm.rotation, knee, solved.solved_elbow - knee},
             core::RigidMove{step ? core::Between({}, step->foot, step->part) : core::Quat{}, ankle, to - ankle}};
    return true;
}

}  // namespace

BodySize SizeFor(float standing_eyes, float shoulders_lower) noexcept {
    const float missing = std::clamp(standing_eyes - kShouldersUnderEyes - shoulders_lower - kNativeShoulders, -.12f, .36f);
    return {missing * kLegShare, missing * (1 - kLegShare)};
}

Vec3 KneeWay(const std::array<Vec3, 3>& leg, Vec3 ahead) noexcept {
    const auto line = leg[2] - leg[0], thigh = leg[1] - leg[0];
    const float span = core::Dot(line, line);
    const auto way = thigh - line * (span > .01f ? core::Dot(thigh, line) / span : 0) + ahead * .03f;
    return way * (1 / std::max(core::Length(way), .001f));
}

RiderHold LowSeat(const decima::ArmPoseSample& native, const ArmAnchor& anchor, BodySize size) noexcept {
    const float under = kShouldersUnderEyes + anchor.shoulders_lower, most = .20f + anchor.shoulders_lower;  // the seat goes down by 19 cm from its standard
    const float shoulders = (native.joints[0].model.z + native.joints[3].model.z) * .5f + size.waist;
    return {{0, 0, -std::clamp(shoulders + under - anchor.eyes.z, 0.f, most)}};
}

std::optional<BodyLift> LiftBody(const decima::ArmPoseSample& native, const ArmAnchor& anchor, const core::Pose& head,
                                 BodySize size, float part, const std::optional<Wall>& wall,
                                 const std::optional<Rungs>& rungs, const RiderHold& rider) noexcept {
    const auto from = rider.hips;
    const bool held = core::Length(from) > 0;  // a rider, whose hips come to under his eyes first
    if (!native.spine || !native.legs || !(part > 0 || held) || !(held ? OnShoulders(native, anchor, kRiderReach) : OnShoulders(native, anchor)))
        return {};
    const auto& joints = *native.spine;
    const auto& hips = native.legs->hips;
    const float waist = core::Length(joints.back() - hips);
    if (!(waist > .05f)) return {};
    BodyLift lift;
    for (std::size_t i = 0; i < joints.size(); ++i) lift.spine[i] = (joints[i] - hips) * (size.waist / waist);

    const auto model = [&](Vec3 v) { return anchor.right * v.x + anchor.up * v.y + anchor.back * v.z; };
    const float level = std::hypot(anchor.right.x, anchor.right.y);
    if (!(level > .1f)) return {};
    const Vec3 ahead{-anchor.right.y / level, anchor.right.x / level, 0};
    const auto neck = anchor.eyes + model(head.position) + anchor.back * core::Stance::kEyeSetback +
                      model(core::Rotate(head.orientation, kNeckFromEyes));
    const auto middle = (native.joints[0].model + native.joints[3].model) * .5f + lift.chest() + from;
    const auto foot = joints.front() + lift.spine.front() + from;
    const float trunk = core::Length(middle - foot);

    // Under the neck of a level head, which is where the trunk hangs from. The animation of a crouch may sit farther back.
    // The chest goes back to be seen from above, and the hips with it: a trunk that only leans tips the chest up to the eyes. A
    // bend over something keeps them where they are.
    constexpr float kMostBack = .14f, kBentOver = .20f;
    const float back = std::clamp(core::Dot(anchor.eyes - ahead * kNeckBehindEyes - foot, ahead), -kMostBack, 0.f);
    // As high as an upright trunk under the shoulders asks for, and never higher than the hips of this body when it stands. A
    // head that goes down in the room takes the hips along as far as a deep squat, and only then does the trunk fold.
    constexpr float kSquat = .28f;  // from the ankles to the hips
    const float most = std::max(kNativeHips + size.legs - joints.front().z - from.z, size.legs);
    const float ankles = (native.legs->joints[0][2].z + native.legs->joints[1][2].z) * .5f;
    const auto hips_under = [&](Vec3 at, float steep, float room) {
        const float leaned = std::clamp((core::Dot(at - anchor.eyes, ahead) + kNeckBehindEyes) / kBentOver, 0.f, 1.f);
        auto move = ahead * back;
        const auto shoulders = at - Vec3{0, 0, kShouldersUnderNeck + anchor.shoulders_lower + .04f * steep}, across = shoulders - foot - move;
        const float aside = std::hypot(across.x, across.y);
        move.z = across.z - std::sqrt(std::max(trunk * trunk - aside * aside, trunk * trunk * .1225f));
        if (rungs) move = OffTheRungs(*rungs, shoulders, foot + move) - foot;
        const float rise = move.z;
        move = move - ahead * (room * (1 - leaned * leaned * (3 - 2 * leaned)));
        move.z = std::clamp(rise, std::min(ankles + kSquat - hips.z - from.z, 0.f), std::max(0.f, most));
        return from + move * part;
    };
    // A nod brings the eyes 16 cm down to the chest. What hangs in front of it is as deep as a hand is long, so in the last part of
    // the nod the whole body gives way a little.
    const auto move = hips_under(neck, SteepNod(-model(core::Rotate(head.orientation, {0, 0, -1})).z), RoomToLookDown(anchor, head));
    const auto rest = hips_under(anchor.eyes + model(kNeckFromEyes), 0, 0);  // and for the boots on a wall, under a level head

    for (auto& joint : lift.spine) joint = joint * part + move;
    lift.lower.hips = {{}, hips, move};
    const float longer = 1 + part * size.legs / kNativeLegs;
    for (std::size_t side = 0; side < 2; ++side) {
        const auto& leg = native.legs->joints[side];
        auto step = wall ? StepOnWall(*wall, *native.legs, rest, move, side, core::Length(leg[1] - leg[0]) * longer,
                                      core::Length(leg[2] - leg[1]) * longer) : std::nullopt;
        if (step) step->part *= part;
        const auto way = KneeWay(leg, ahead);
        if (!Leg(leg, move, way + (rider.knees[side] - way) * rider.part, longer, step, lift.lower.legs[side])) return {};
    }
    return lift;
}

decima::ArmPoseSample Lifted(decima::ArmPoseSample pose, const BodyLift& lift) noexcept {
    const auto chest = lift.chest();
    for (auto& joint : pose.joints) joint.model = joint.model + chest;
    for (auto& hand : pose.hands) {
        if (!hand) continue;
        for (auto* at : {&hand->index, &hand->middle, &hand->little}) *at = *at + chest;
        for (auto& tip : hand->tips) tip.model = tip.model + chest;
    }
    for (std::size_t i = 0; pose.spine && i < pose.spine->size(); ++i) (*pose.spine)[i] = (*pose.spine)[i] + lift.spine[i];
    for (auto& socket : pose.sockets) if (socket) socket = *socket + chest;
    return pose;
}

core::RigidMove FromNative(core::RigidMove solved, Vec3 lifted) noexcept {
    return {solved.rotation, solved.pivot - lifted, solved.move + lifted};
}

Torso FromNative(Torso torso, const BodyLift& lift) noexcept {
    for (std::size_t i = 0; i < torso.spine.size(); ++i) torso.spine[i] = FromNative(torso.spine[i], lift.spine[i]);
    torso.shoulders = FromNative(torso.shoulders, lift.chest());
    if (torso.clavicles) torso.clavicles = FromNative(*torso.clavicles, lift.chest());
    return torso;
}

void NoteCameraLift(float metres) noexcept { g_camera_lift.store(metres, std::memory_order_relaxed); }
float CameraLift() noexcept { return g_camera_lift.load(std::memory_order_relaxed); }

}  // namespace ds2
