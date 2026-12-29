// Where the elbows go for the five places of lab/trials/reach.py, with the head looking ahead and looking down.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/stance.h"
#include "core/support_grip.h"
#include "ds2/arm_sample_trial.h"
#include "ds2/arm_retarget.h"
#include "ds2/arm_torso.h"

namespace {
using namespace ds2;
using core::Vec3;

constexpr float kPi = 3.14159265f;

void Check(bool ok, const char* what, const char* place, float a = 0, float b = 0, float c = 0) {
    if (ok) return;
    std::fprintf(stderr, "arm reach: %s: %s (%.3f, %.3f, %.3f)\n", place, what, a, b, c);
    std::exit(1);
}

core::Quat About(Vec3 axis, float degrees) {
    const float half = degrees * kPi / 360;
    return {axis.x * std::sin(half), axis.y * std::sin(half), axis.z * std::sin(half), std::cos(half)};
}

// As the simulator turns a grip: yaw about up, then pitch about right, then roll about the way it points.
core::Quat Turn(float yaw, float pitch, float roll) {
    return core::Multiply(About({0, 1, 0}, yaw), core::Multiply(About({1, 0, 0}, pitch), About({0, 0, 1}, roll)));
}

// A player at rest, stooped and turned to the left about the hips, with the bones of the game's arms.
struct Fixture {
    decima::ArmPoseSample pose{{123, 80, {37, 38, 39, 7, 8, 9}}, {}};
    ArmAnchor anchor{{0, 0.065f, 1.62f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};

    Fixture() {
        pose.spine = {Vec3{-0.001f, -0.008f, 0.999f}, {0.009f, 0.015f, 1.064f}, {0.019f, 0.038f, 1.129f}, {0.033f, 0.066f, 1.192f}};
        const std::array<Vec3, 2> shoulders{Vec3{-0.099f, 0.227f, 1.313f}, Vec3{0.232f, 0.025f, 1.329f}};
        const std::array<Vec3, 2> upper{Vec3{-0.143f, -0.011f, -0.245f}, Vec3{0.123f, -0.111f, -0.231f}};
        const std::array<Vec3, 2> forearm{Vec3{0.113f, 0.152f, -0.151f}, Vec3{0.020f, 0.221f, -0.095f}};
        for (std::size_t side = 0; side < 2; ++side) {
            pose.joints[3 * side].model = shoulders[side];
            pose.joints[3 * side + 1].model = shoulders[side] + upper[side];
            pose.joints[3 * side + 2].model = shoulders[side] + upper[side] + forearm[side];
        }
    }
};

// Outward, forward and up of the elbow from its shoulder, each from the least to the most in metres.
struct Range {
    float low, high;
    bool Holds(float v) const { return low <= v && v <= high; }
};
constexpr Range kAny{-1, 1};

// The same places and the same ranges as lab/trials/reach.py: the right grip from the neutral eyes (right, up, back), its
// yaw, pitch and roll, and the pitch of a head that watches it.
struct Place {
    const char* name;
    Vec3 grip;
    float yaw, pitch, roll, watched;
    std::array<Range, 3> natural;
};
const std::array<Place, 5> kPlaces{{
    {"front", {0.17f, -0.45f, -0.4f}, 0, 70, 0, -25, {kAny, Range{0, 1}, Range{-1, -0.05f}}},
    {"hip", {0.25f, -0.8f, 0}, 0, 10, 0, -60, {Range{-1, 0.17f}, Range{-1, -0.03f}, Range{-1, -0.02f}}},
    {"overhead", {0.25f, 0.3f, -0.15f}, 0, 160, 0, 40, {Range{0, 1}, kAny, Range{0.05f, 1}}},
    {"across", {-0.1f, -0.35f, -0.25f}, 60, 80, 0, -45, {Range{-1, 0.05f}, Range{0, 1}, Range{-1, -0.05f}}},
    {"behind", {0.2f, -0.1f, 0.1f}, 0, 190, 0, 0, {Range{0.1f, 1}, kAny, Range{0, 1}}},
}};

// A head that nods about its neck, as a person's does: the eyes go down and forward as it turns.
core::Pose Nod(float pitch) {
    constexpr Vec3 neck{0, -0.1f, 0.08f};
    core::Pose head{About({1, 0, 0}, pitch), {}};
    head.position = neck - core::Rotate(head.orientation, neck);
    return head;
}

struct Solved {
    std::array<Vec3, 2> elbow, shoulder;  // outward, forward and up of the elbow from its shoulder; the shoulder in the model
};

// Both hands at the place, solved for a head with this pitch, the way the session does it.
Solved Reach(const Place& place, float head_pitch) {
    const Fixture f;
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);  // the player stands where the headset started
    const auto torso = StandUnderHead(f.pose, f.anchor, stance.Place(Nod(head_pitch)), 1);
    Check(torso.has_value(), "the trunk stands up", place.name);
    GripPoses grips;
    for (std::size_t side = 0; side < 2; ++side) {
        const float out = side == 0 ? -1.f : 1.f;  // the left hand is the right one mirrored
        grips[side] = stance.OverTheBody({Turn(out * place.yaw, place.pitch, out * place.roll), {out * place.grip.x, place.grip.y, place.grip.z}});
    }
    const auto arms = ReachGrips(f.pose, f.anchor, grips, torso);
    Solved solved{};
    for (std::size_t side = 0; side < 2; ++side) {
        Check(arms[side].has_value(), "both arms reach", place.name);
        const float out = side == 0 ? -1.f : 1.f;
        const auto elbow = arms[side]->ik.solved_elbow - arms[side]->shoulder;
        solved.elbow[side] = {elbow.x * out, elbow.y, elbow.z};
        solved.shoulder[side] = arms[side]->shoulder;
    }
    return solved;
}

void ForearmRollInTheRecordedStandingPose(bool loses_knuckles = false) {
    // Native joint centers and sockets from S044/005-bodymarks, front, on the same scene as 028-roll.
    Fixture f;
    f.anchor.eyes = {0, 0, 1.7905f};
    f.pose.spine = {Vec3{-.015640f, -.006143f, .975051f}, {-.006984f, .016003f, 1.040889f},
                    {.002393f, .039641f, 1.106106f}, {.015602f, .069139f, 1.168198f}};
    f.pose.map.clavicles = {36, 6};
    f.pose.sockets = {Vec3{.072248f, .213206f, 1.309746f}, Vec3{.105484f, .191215f, 1.313176f}};
    constexpr std::array joints{
        Vec3{-.116134f, .236772f, 1.284770f}, Vec3{-.264298f, .206159f, 1.044482f}, Vec3{-.151377f, .345314f, .882374f},
        Vec3{.214181f, .033583f, 1.311358f}, Vec3{.337662f, -.082300f, 1.083326f}, Vec3{.356281f, .133778f, .976918f}};
    for (std::size_t i = 0; i < joints.size(); ++i) f.pose.joints[i].model = joints[i];
    for (std::size_t side = 0; side < 2; ++side) {
        const auto wrist = joints[3 * side + 2];
        // Hand orientation enables the real wrist offset. Synthetic knuckles do not set the elbow plane.
        f.pose.hands[side] = decima::ArmPoseSample::Hand{wrist + Vec3{0, .09f, .03f}, wrist + Vec3{0, .10f, 0},
                                                       wrist + Vec3{0, .08f, -.04f}, {}};
    }
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto torso = StandUnderHead(f.pose, f.anchor, stance.Place({}), 1);
    Check(torso.has_value(), "track the neutral standing pose", "roll");
    std::array<std::array<Vec3, 13>, 2> path;
    for (std::size_t i = 0; i < path[0].size(); ++i) {
        GripPoses grips;
        for (std::size_t side = 0; side < 2; ++side) {
            const float out = side ? 1.f : -1.f;
            // The same rotation and grip points as lab/trials/roll.py, relative to the neutral head.
            const float angle = out * (static_cast<float>(i) * 15.f - 90.f) * kPi / 180.f;
            constexpr float pitch = 70.f * kPi / 180.f;
            constexpr float degrees = 180.f / kPi;
            const auto yaw = std::atan2(std::sin(angle) * std::sin(pitch), std::cos(pitch));
            const auto bend = std::asin(std::cos(angle) * std::sin(pitch));
            const auto roll = std::atan2(-std::sin(angle), std::cos(angle) * std::cos(pitch));
            // xr-sim applies reported roll about -Z. Turn() takes the mathematical +Z angle.
            grips[side] = stance.OverTheBody({Turn(yaw * degrees, bend * degrees, -roll * degrees), {out * .17f, -.45f, -.40f}});
        }
        auto native = f.pose;
        if (loses_knuckles && i == 0) native.hands = {};
        const auto arms = ReachGrips(native, f.anchor, grips, torso, false, {true, true});
        for (std::size_t side = 0; side < 2; ++side) {
            Check(arms[side].has_value(), "both wrists stay attached while rolling", "roll");
            const auto elbow = arms[side]->ik.solved_elbow - arms[side]->shoulder;
            path[side][i] = {elbow.x * (side ? 1.f : -1.f), elbow.y, elbow.z};
        }
    }
    for (std::size_t side = 0; side < path.size(); ++side) {
        const auto& points = path[side];
        const auto up = points.front() - points[6], down = points.back() - points[6];
        const char* where = side ? "recorded roll, right" : "recorded roll, left";
        Check(down.x > .02f && down.z > .03f, "palm-down moves out and up", where, down.x, down.y, down.z);
        Check(points.back().x >= points[11].x - .002f, "the elbow must keep its outward travel through full pronation",
              where, points[11].x, points.back().x);
        Check(up.x < -.02f && up.z < 0 && points.front().x > -.02f,
              "palm-up moves down and in without crossing the shoulder", where, up.x, up.y, up.z);
        for (std::size_t i = 1; i < points.size(); ++i) {
            const float step = core::Length(points[i] - points[i - 1]);
            Check(step < .04f, "a 15-degree roll cannot move the elbow by 4 cm", where, step);
        }
    }
}

struct IdleRoll {
    float eye;
    std::array<Vec3, 4> spine;
    std::array<Vec3, 2> sockets;
    std::array<Vec3, 6> joints;
    std::array<Vec3, 2> grips;
};
// The three samples around the measured discontinuity in S048/028-roll.
constexpr std::array kIdleRoll{
    IdleRoll{1.8007210f,
        {Vec3{-0.0214517f, -0.0293836f, 0.9839244f}, Vec3{-0.0121529f, -0.0076821f, 1.0498226f}, Vec3{-0.0016576f, 0.0155634f, 1.1150107f}, Vec3{0.0112264f, 0.0418945f, 1.1785771f}},
        {Vec3{0.0693324f, 0.1781405f, 1.3271055f}, Vec3{0.1019825f, 0.1552120f, 1.3299787f}},
        {Vec3{-0.1181846f, 0.2093649f, 1.3041174f}, Vec3{-0.2579846f, 0.1976786f, 1.0572189f}, Vec3{-0.1417093f, 0.3389781f, 0.8994279f}, Vec3{0.2094498f, -0.0032402f, 1.3269701f}, Vec3{0.3361370f, -0.1051876f, 1.0941153f}, Vec3{0.3633678f, 0.1125033f, 0.9929495f}},
        {Vec3{0.0000000f, 70.0000000f, -0.0000000f}, Vec3{0.0000000f, 70.0000000f, -0.0000000f}}},
    IdleRoll{1.8007210f,
        {Vec3{-0.0301182f, -0.0364827f, 0.9816144f}, Vec3{-0.0204928f, -0.0128564f, 1.0467999f}, Vec3{-0.0106088f, 0.0111483f, 1.1118082f}, Vec3{0.0032291f, 0.0407076f, 1.1737336f}},
        {Vec3{0.0598295f, 0.1823709f, 1.3177055f}, Vec3{0.0931382f, 0.1604200f, 1.3206528f}},
        {Vec3{-0.1283186f, 0.2032963f, 1.2888992f}, Vec3{-0.2766141f, 0.1766449f, 1.0481895f}, Vec3{-0.1699370f, 0.3199616f, 0.8855085f}, Vec3{0.2004807f, 0.0021695f, 1.3105757f}, Vec3{0.3254236f, -0.1128672f, 1.0829776f}, Vec3{0.3440616f, 0.1044677f, 0.9790512f}},
        {Vec3{-35.4166128f, 65.1857831f, 38.0762506f}, Vec3{35.4166128f, 65.1857831f, -38.0762506f}}},
    IdleRoll{1.8007210f,
        {Vec3{-0.0297366f, -0.0342150f, 0.9829073f}, Vec3{-0.0200352f, -0.0109788f, 1.0482216f}, Vec3{-0.0098653f, 0.0129874f, 1.1132000f}, Vec3{0.0038338f, 0.0419740f, 1.1754262f}},
        {Vec3{0.0606104f, 0.1830230f, 1.3199309f}, Vec3{0.0938820f, 0.1610070f, 1.3228117f}},
        {Vec3{-0.1275456f, 0.2055145f, 1.2924511f}, Vec3{-0.2764751f, 0.1780541f, 1.0521931f}, Vec3{-0.1713779f, 0.3220020f, 0.8891129f}, Vec3{0.2026564f, 0.0037023f, 1.3135215f}, Vec3{0.3258759f, -0.1094289f, 1.0840369f}, Vec3{0.3395410f, 0.1092231f, 0.9821555f}},
        {Vec3{-53.9476113f, 54.4686522f, 59.3576580f}, Vec3{53.9476113f, 54.4686522f, -59.3576580f}}}
};

void RecordedArmRollDuringIdleAnimation() {
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    std::array<Vec3, 2> previous{};
    std::array<float, 2> maximum{};
    for (std::size_t frame = 0; frame < kIdleRoll.size(); ++frame) {
        const auto& sample = kIdleRoll[frame];
        Fixture fixture;
        fixture.anchor.eyes = {0, 0, sample.eye};
        fixture.pose.spine = sample.spine;
        fixture.pose.map.clavicles = {36, 6};
        for (std::size_t side = 0; side < 2; ++side) {
            fixture.pose.sockets[side] = sample.sockets[side];
            const auto wrist = sample.joints[side * 3 + 2];
            fixture.pose.hands[side] = decima::ArmPoseSample::Hand{wrist + Vec3{0, .09f, .03f},
                wrist + Vec3{0, .10f, 0}, wrist + Vec3{0, .08f, -.04f}, {}};
        }
        for (std::size_t i = 0; i < sample.joints.size(); ++i) fixture.pose.joints[i].model = sample.joints[i];
        const auto torso = StandUnderHead(fixture.pose, fixture.anchor, stance.Place({}), 1);
        Check(torso.has_value(), "the recorded torso is valid", "idle roll");
        GripPoses grips;
        for (std::size_t side = 0; side < 2; ++side) {
            const auto rotation = sample.grips[side];
            grips[side] = stance.OverTheBody({Turn(rotation.x, rotation.y, -rotation.z),
                                             {side ? .17f : -.17f, -.45f, -.40f}});
        }
        const auto arms = ReachGrips(fixture.pose, fixture.anchor, grips, torso);
        for (std::size_t side = 0; side < 2; ++side) {
            Check(arms[side].has_value(), "the recorded wrists reach", "idle roll");
            const auto elbow = arms[side]->ik.solved_elbow - arms[side]->shoulder;
            if (frame) {
                const float step = core::Length(elbow - previous[side]);
                maximum[side] = std::max(maximum[side], step);
            }
            previous[side] = elbow;
        }
    }
    Check(maximum[0] < .04f && maximum[1] < .04f, "the animated shoulder stays under the 4 cm single-step limit",
          "idle roll", maximum[0], maximum[1]);
}


void LongGunProbeStaysInsideTheRecordedArmReach() {
    Fixture f;
    f.anchor.eyes = {0, 0, 1.787976f};
    // Arm links and carried shoulder centres at 032911/006, after removing the reported shoulder glide.
    constexpr std::array joints{
        Vec3{-.209121f, .002949f, 1.350764f}, Vec3{-.100484f, .248908f, 1.441939f}, Vec3{-.004761f, .454727f, 1.524440f},
        Vec3{.185422f, -.006580f, 1.336101f}, Vec3{.264109f, .259632f, 1.395832f}, Vec3{.130000f, .330161f, 1.584000f}};
    for (std::size_t i = 0; i < joints.size(); ++i) f.pose.joints[i].model = joints[i];
    for (std::size_t side = 0; side < 2; ++side) {
        const auto wrist = joints[3 * side + 2];
        f.pose.hands[side] = decima::ArmPoseSample::Hand{wrist + Vec3{0, .09f, .03f}, wrist + Vec3{0, .10f, 0},
                                                       wrist + Vec3{0, .08f, -.04f}, {}};
    }
    const auto forward = Turn(0, 90, 0);
    const auto wrist_gap = [&](const GripPoses& grips, core::Vec3 left, bool supporting) {
        const auto arms = ReachGrips(f.pose, f.anchor, grips, {}, supporting);
        Check(arms[0].has_value(), "the left native chain exists", "fore-end");
        return core::Length(arms[0]->ik.solved_wrist - (f.anchor.eyes + Vec3{left.x, -left.z, left.y}));
    };
    const core::Pose old_right{forward, {.1f, -.20f, -.40f}}, right{forward, {.02f, -.29f, -.15f}};
    const core::Pose old_left{forward, {.1f, -.20f, -.70f}};
    const float overreach = wrist_gap({old_left, old_right}, old_left.position, false);
    // These controllers exceeded the arm's own length by more than 7 cm. The glove goes there all the same.
    Check(overreach < .09f, "the wrist stays behind a grip that the arm alone cannot reach", "fore-end", overreach);
    const auto front = core::SupportGrip(right, true).position;
    const core::Vec3 offset{.08f, .055f, 0};
    for (const auto at : {front, front + offset}) {
        const float free = wrist_gap({core::Pose{forward, at}, right}, at, false);
        const auto turn = core::RotationBetween(core::Rotate(forward, {0, -1, 0}), at - right.position);
        const core::Pose aiming{core::Multiply(turn, forward), right.position};
        const float held = wrist_gap({core::SupportGrip(aiming, true), aiming}, at, true);
        Check(free < .15f && held < .15f, "the corrected pose reaches before and during support", "fore-end", free, held);
    }
}

void ElbowsAreNaturalWhereverTheHeadLooks() {
    for (const auto& place : kPlaces) {
        for (const float pitch : {0.f, place.watched, -60.f}) {
            const auto solved = Reach(place, pitch);
            for (const auto& elbow : solved.elbow) {
                const bool natural = place.natural[0].Holds(elbow.x) && place.natural[1].Holds(elbow.y) && place.natural[2].Holds(elbow.z);
                char where[64];
                std::snprintf(where, sizeof where, "%s, head pitched %.0f", place.name, pitch);
                Check(natural, "the elbow is out of its natural place (outward, forward, up)", where, elbow.x, elbow.y, elbow.z);
            }
        }
    }
}

void TheHeadDoesNotMoveTheArms() {
    for (const auto& place : kPlaces) {
        const auto ahead = Reach(place, 0);
        for (const float pitch : {place.watched, -60.f}) {
            const auto looking = Reach(place, pitch);
            for (std::size_t side = 0; side < 2; ++side) {
                const auto moved = looking.elbow[side] - ahead.elbow[side], slid = looking.shoulder[side] - ahead.shoulder[side];
                Check(core::Length(moved) < 0.01f, "a nod moves the elbow", place.name, moved.x, moved.y, moved.z);
                Check(core::Length(slid) < 0.01f, "a nod moves the shoulder that the arm hangs from", place.name, slid.x, slid.y, slid.z);
            }
        }
    }
}

void RaisedHandsLeaveRoomForTheElbows() {
    Fixture f;
    f.pose.map.clavicles = {36, 6};
    f.anchor.eyes = {0, 0, 1.72f};
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    GripPoses grips;
    for (std::size_t side = 0; side < 2; ++side) {
        const float out = side ? 1.f : -1.f;
        const auto w = f.pose.joints[3 * side + 2].model;
        f.pose.hands[side] = decima::ArmPoseSample::Hand{
            w + Vec3{0, .09f, .03f}, w + Vec3{0, .10f, 0}, w + Vec3{0, .08f, -.04f}, {}};
        // In the live feed the neck uses Place and the eyes and both hands use OverTheBody.
        grips[side] = stance.OverTheBody({Turn(0, 45, 0), {out * .21f, -.30f, -.20f}});
    }
    for (const float pitch : {0.f, -30.f, -45.f, -60.f}) {
        const auto torso = StandUnderHead(f.pose, f.anchor, stance.Place(Nod(pitch)), 1);
        Check(torso.has_value(), "the trunk under the hands is present", "close");
        const auto arms = ReachGrips(f.pose, f.anchor, grips, torso);
        for (std::size_t side = 0; side < 2; ++side) {
            Check(arms[side] && arms[side]->ik.status == core::ArmIkStatus::Ok, "a wrist near the face is reachable", "close");
            const auto& arm = *arms[side];
            const auto upper = arm.shoulder - arm.ik.solved_elbow;
            const auto lower = arm.ik.solved_wrist - arm.ik.solved_elbow;
            const float angle = std::acos(core::Dot(upper, lower) / (core::Length(upper) * core::Length(lower))) * 180 / kPi;
            Check(angle > 48.f, "the two arm bones should not fold together", "close", angle);
            Check(arm.glide.y < -.04f && arm.glide.z > .01f && core::Length(arm.glide) <= .05001f,
                  "bring the shoulder up and back within the socket travel", "close", arm.glide.x, arm.glide.y, arm.glide.z);
            const auto wrist = Vec3{side ? .24f : -.24f, .14343146f, 1.47656854f};
            Check(core::Length(arm.ik.solved_wrist - wrist) < .0001f, "keep the wrist with the controller", "close");
            const auto& bent = arm.ik.solved_elbow;
            Check(bent.z > 1.316f && bent.y < wrist.y && std::abs(bent.x) < .45f,
                  "the elbow follows the shoulder up and back without flaring", "close", bent.x, bent.y, bent.z);
            const auto shoulder = f.pose.joints[3 * side].model;
            const auto sleeve = core::Apply(torso->clavicles.value_or(torso->spine.back()), shoulder) + arm.glide;
            Check(core::Length(arm.shoulder - sleeve) < .05f, "the sleeve follows the opening shoulder", "close");
            const auto elbow = f.pose.joints[3 * side + 1].model;
            Check(std::abs(core::Length(upper) - core::Length(shoulder - elbow)) < .0001f &&
                  std::abs(core::Length(lower) - core::Length(f.pose.joints[3 * side + 2].model - elbow)) < .0001f,
                  "the arm opens without stretching either bone", "close");
        }
    }
}

void AGripInsideTheShoulderKeepsItsBendPlane() {
    Fixture f;
    f.pose.map.clavicles = {36, 6};
    f.anchor.eyes = {0, 0, 1.62f};
    const auto w = f.pose.joints[2].model;
    f.pose.hands[0] = decima::ArmPoseSample::Hand{
        w + Vec3{0, .09f, .03f}, w + Vec3{0, .10f, 0}, w + Vec3{0, .08f, -.04f}, {}};
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto torso = StandUnderHead(f.pose, f.anchor, stance.Place(Nod(-30)), 1);
    Check(torso.has_value(), "the folded arm has a trunk", "folded");
    // Level with the eyes the wrist is at the shoulder, which stands ten centimetres behind them.
    for (const float depth : {-.016f, -.012f, -.008f, -.004f, 0.f}) {
        const auto hand = stance.OverTheBody({Turn(0, 70, 0), {-.16f, -.30f, -depth}});
        const auto arms = ReachGrips(f.pose, f.anchor, {hand, std::nullopt}, torso);
        Check(arms[0] && !arms[1] && core::Length(arms[0]->glide) < .0001f,
              "an almost fully folded arm keeps the reachable axis instead of snapping at the inner limit", "folded");
    }
}

void LeanDownToTheCargo() {
    Fixture f;
    f.pose.map.clavicles = {36, 6};
    f.anchor.eyes = {0, 0, 1.72f};
    for (auto& v : *f.pose.spine) v.z -= .44f;
    for (auto& joint : f.pose.joints) joint.model.z -= .44f;
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    for (std::size_t side = 0; side < 2; ++side) {
        const auto w = f.pose.joints[3 * side + 2].model;
        f.pose.hands[side] = decima::ArmPoseSample::Hand{
            w + Vec3{0, .09f, .03f}, w + Vec3{0, .10f, 0}, w + Vec3{0, .08f, -.04f}, {}};
    }
    // The knees have lowered the body by 44 cm. The head goes another 40 cm down and 24 cm forward.
    for (const float pitch : {-30.f, -45.f, -65.f}) {
        const auto head = stance.Place({Turn(0, pitch, 0), {0, -.84f, -.24f}});
        const auto torso = StandUnderHead(f.pose, f.anchor, head, 1);
        Check(torso.has_value(), "keep the trunk during a low reach", "cargo");
        for (const float front : {.15f, .30f, .45f}) {
            GripPoses grips;
            for (std::size_t i = 0; i < 2; ++i)
                grips[i] = stance.OverTheBody({Turn(0, 45, 0), {i ? .16f : -.16f, -1.44f, -front}});
            const auto arms = ReachGrips(f.pose, f.anchor, grips, torso);
            for (std::size_t i = 0; i < 2; ++i) {
                Check(arms[i] && arms[i]->ik.status == core::ArmIkStatus::Ok, "the wrists can reach the low grips", "cargo");
                const auto wrist = Vec3{i ? .19f : -.19f, front - .05656854f, .33656854f};
                Check(core::Length(arms[i]->ik.solved_wrist - wrist) < .0001f,
                      "clearing the collar cannot push a reachable wrist away from its controller", "cargo");
            }
        }
    }
    // A crouched reach past the left or right knee. The held cargo stays at the
    // controller even when one wrist is almost at its shoulder's inner limit.
    const auto check = [&](float turn, float pitch, float down, float lean, float reach, float drop) {
        const auto head = stance.Place({Turn(turn, pitch, 0), {0, -down, -lean}});
        const auto torso = StandUnderHead(f.pose, f.anchor, head, 1);
        Check(torso.has_value(), "the bends have a continuous spine", "low grips");
        GripPoses grips;
        for (std::size_t i = 0; i < 2; ++i)
            grips[i] = stance.OverTheBody({Turn(0, 45, 0), {i ? .16f : -.16f, -down - drop, -reach}});
        const auto arms = ReachGrips(f.pose, f.anchor, grips, torso);
        for (std::size_t i = 0; i < 2; ++i) {
            Check(arms[i] && arms[i]->ik.status == core::ArmIkStatus::Ok, "both grips remain reachable", "low grips", turn, pitch, down);
            const auto wrist = Vec3{i ? .19f : -.19f, reach - .05656854f, 1.72f - down - drop + .05656854f};
            Check(core::Length(arms[i]->ik.solved_wrist - wrist) < .0001f && core::Length(arms[i]->glide) <= .05001f,
                  "a bent reach preserves the wrist within the existing glide limit", "low grips");
        }
    };
    for (const float yaw : {-40.f, 40.f}) check(yaw, -65, .94f, .24f, .45f, .60f);
    check(0, -30, .84f, .16f, .15f, .22f);
}

void ReachPastTheKnees() {
    const float kLow = .12f;  // the wrists below are 1.72 m fixtures, lowered with the view
    Fixture f;
    f.pose.map.clavicles = {36, 6};
    f.anchor.eyes = {0, 0, 1.72f - kLow};  // where the view stands now
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto head = stance.Place({Turn(0, -30, 0), {0, -.50f, -.08f}});
    const auto torso = StandUnderHead(f.pose, f.anchor, head, 1);
    Check(torso.has_value(), "the low trunk is available", "knees");
    const auto middle = (f.pose.joints[0].model + f.pose.joints[3].model) * .5f;
    GripPoses grips;
    for (std::size_t i = 0; i < 2; ++i) {
        const auto w = f.pose.joints[3 * i + 2].model;
        f.pose.hands[i] = decima::ArmPoseSample::Hand{
            w + Vec3{0, .09f, .03f}, w + Vec3{0, .10f, 0}, w + Vec3{0, .08f, -.04f}, {}};
        grips[i] = stance.OverTheBody({Turn(0, 45, 0), {i ? .16f : -.16f, -1.10f + kLow, -.45f}});
    }
    // At a shallower bend the wrists come close to the shoulders. Stopping the
    // inner correction part way through leaves both wrists just out of reach.
    for (const float pitch : {-65.f, -75.f}) {
        const auto looking = stance.Place({Turn(0, pitch, 0), {0, -.32f, -.16f}});
        const auto bent = StandUnderHead(f.pose, f.anchor, looking, 1);
        GripPoses close;
        for (std::size_t i = 0; i < 2; ++i)
            close[i] = stance.OverTheBody({Turn(0, 45, 0), {i ? .16f : -.16f, -.54f, -.15f}});
        const auto folded = ReachGrips(f.pose, f.anchor, close, bent);
        for (std::size_t i = 0; i < 2; ++i) {
            const auto wrist = Vec3{i ? .19f : -.19f, .09343146f, 1.23656854f - kLow};
            Check(folded[i] && folded[i]->ik.status == core::ArmIkStatus::Ok &&
                  core::Length(folded[i]->ik.solved_wrist - wrist) < .0001f && core::Length(folded[i]->glide) < .011f,
                  "a wrist folded near the shoulder stays at the controller", "knees", pitch);
        }
    }
    const auto fixed = ReachGrips(f.pose, f.anchor, grips, torso);
    for (std::size_t i = 0; i < 2; ++i)
        f.pose.sockets[i] = middle + (f.pose.joints[3 * i].model - middle) * .15f;
    const auto extended = ReachGrips(f.pose, f.anchor, grips, torso);
    const auto gun = ReachGrips(f.pose, f.anchor, grips, torso, true);
    for (std::size_t i = 0; i < 2; ++i) {
        Check(fixed[i] && !fixed[i]->socket_turn && gun[i] && !gun[i]->socket_turn,
              "leave a missing socket or supported weapon alone", "knees");
        Check(extended[i] && extended[i]->socket_turn, "the clavicle helps the hand reach below the knees", "knees");
        const auto& arm = *extended[i];
        const auto wrist = Vec3{i ? .19f : -.19f, .39343146f, .67656854f};
        const auto error = core::Length(wrist - arm.ik.solved_wrist);
        Check(error < .0001f, "nothing is missing at full arm extension", "knees", error);
        const auto socket = *f.pose.sockets[i];
        const auto pivot = core::Apply(torso->clavicles.value_or(torso->spine.back()), socket) + arm.glide;
        const auto shoulder = f.pose.joints[3 * i].model;
        const auto elbow = f.pose.joints[3 * i + 1].model;
        Check(std::abs(core::Length(shoulder - socket) - core::Length(arm.shoulder - pivot)) < .0001f &&
              std::abs(core::Length(arm.ik.solved_shoulder - arm.ik.solved_elbow) - core::Length(shoulder - elbow)) < .0001f &&
              core::Length(arm.away) < .022f, "neither the clavicle nor the arm lengthens", "knees");
        Check(core::Length(arm.glide) <= .05001f && arm.socket_turn->w >= std::cos(decima::ArmMove::kMaximumTurn / 2) - .00001f,
              "the sleeve stays within both limits", "knees");
    }
    // A shorter, angled clavicle has less leverage. It must not spin just as the hand
    // runs out of reach, or pull the other hand along with it.
    const auto span = f.pose.joints[3].model - f.pose.joints[0].model;
    const auto x = span * (1 / core::Length(span));
    for (std::size_t side = 0; side < 2; ++side) {
        const auto bone = x * (side ? .09f : -.09f) + core::Cross({0, 0, 1}, x) * .04f + Vec3{0, 0, -.03f};
        f.pose.sockets[side] = f.pose.joints[side * 3].model - bone;
    }
    for (std::size_t side = 0; side < 2; ++side) {
        for (const float front : {.15f, .30f, .45f}) {
            auto hands = grips;
            Vec3 prior{}, still{};
            for (int i = 0; i <= 100; ++i) {
                hands[side] = stance.OverTheBody({Turn(0, 45, 0), {side ? .16f : -.16f, -.82f - i * .004f, -front}});
                const auto arms = ReachGrips(f.pose, f.anchor, hands, torso);
                Check(arms[0] && arms[1], "the two arms remain attached", "short socket");
                const auto step = core::Length(arms[side]->shoulder - prior);
                Check(!i || step <= .0043f, "the shoulder keeps pace with four millimetres of hand travel", "short socket", step);
                Check(!i || core::Length(arms[1 - side]->ik.solved_elbow - still) < .00001f,
                      "the elbow of the opposite hand stays put", "short socket");
                prior = arms[side]->shoulder;
                still = arms[1 - side]->ik.solved_elbow;
            }
        }
    }
}

// Sweep the controller beyond the reach of the animated arm. The whole arm follows the glove.
void TheGlovesGoAsFarAsTheHands() {
    Fixture f;
    f.pose.map.clavicles = {36, 6};
    f.pose.sockets = {Vec3{.072248f, .213206f, 1.309746f}, Vec3{.105484f, .191215f, 1.313176f}};
    f.anchor.eyes = {0, 0, 1.92f};
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto torso = StandUnderHead(f.pose, f.anchor, stance.Place({}), 1);
    Check(torso.has_value(), "the player stands", "held out");
    for (std::size_t side = 0; side < 2; ++side) {
        const auto w = f.pose.joints[3 * side + 2].model;
        f.pose.hands[side] = decima::ArmPoseSample::Hand{
            w + Vec3{0, .09f, .03f}, w + Vec3{0, .10f, 0}, w + Vec3{0, .08f, -.04f}, {}};
    }
    std::array<Vec3, 2> last{};
    float farthest = 0;
    for (float ahead = .35f; ahead < .751f; ahead += .01f) {
        GripPoses grips;
        for (std::size_t i = 0; i < 2; ++i) grips[i] = stance.OverTheBody({Turn(0, 70, 0), {i ? .17f : -.17f, -.15f, -ahead}});
        const auto arms = ReachGrips(f.pose, f.anchor, grips, torso);
        for (std::size_t i = 0; i < 2; ++i) {
            Check(arms[i] && arms[i]->ik.status == core::ArmIkStatus::Ok && arms[i]->missed < .0001f, "the wrist is at the hand", "held out", ahead);
            const auto& arm = *arms[i];
            const auto bone = [&](std::size_t joint) { return core::Length(f.pose.joints[3 * i + joint + 1].model - f.pose.joints[3 * i + joint].model); };
            Check(std::abs(core::Length(arm.ik.solved_elbow - arm.ik.solved_shoulder) - bone(0)) < .0001f &&
                  std::abs(core::Length(arm.ik.solved_wrist - arm.ik.solved_elbow) - bone(1)) < .0001f,
                  "at the end of an arm of the length that the game draws", "held out", ahead);
            const auto start = core::Apply(torso->shoulders, f.pose.joints[3 * i].model);
            farthest = std::max(farthest, core::Length(arm.ik.solved_wrist - start));
            if (ahead > .355f) {
                const auto step = arm.ik.solved_elbow - last[i];
                Check(core::Length(step) < .03f, "and no elbow snaps on the way", "held out", ahead, core::Length(step));
            }
            last[i] = arm.ik.solved_elbow;
        }
    }
    Check(farthest > .73f, "the sweep covers his reach", "held out", farthest);
}

void BringTheHandsPastTheShoulders() {
    Fixture f;
    f.pose.map.clavicles = {36, 6};
    f.anchor.eyes = {0, 0, 1.62f};
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto torso = StandUnderHead(f.pose, f.anchor, stance.Place(Nod(-30)), 1);
    Check(torso.has_value(), "the low shoulders have a trunk", "folded reach");
    const auto center = (f.pose.joints[0].model + f.pose.joints[3].model) * .5f;
    for (std::size_t i = 0; i < 2; ++i) {
        const auto w = f.pose.joints[3 * i + 2].model;
        f.pose.hands[i] = decima::ArmPoseSample::Hand{
            w + Vec3{0, .09f, .03f}, w + Vec3{0, .10f, 0}, w + Vec3{0, .08f, -.04f}, {}};
        f.pose.sockets[i] = center + (f.pose.joints[3 * i].model - center) * .15f;
    }
    std::array<Vec3, 2> prior{}, prior_shoulder{};
    for (int i = 0; i <= 100; ++i) {
        const float depth = .10f + .004f * i;
        GripPoses grips;
        for (std::size_t side = 0; side < 2; ++side)
            grips[side] = stance.OverTheBody({Turn(0, 70, 0), {side ? .16f : -.16f, -.30f, -depth}});
        if (!i) {
            for (const auto view : {ArmView::Board, ArmView::Vehicle}) {
                const auto seated = StandUnderHead(f.pose, f.anchor, stance.Place(Nod(-30)), 1, view);
                const auto arms = ReachGrips(f.pose, f.anchor, grips, seated);
                Check(arms[0] && arms[1] && !arms[0]->socket_turn && !arms[1]->socket_turn,
                      "the seated shoulder keeps its own animation", "folded reach");
            }
            const auto supported = ReachGrips(f.pose, f.anchor, grips, torso, true);
            Check(supported[0] && supported[1] && !supported[0]->socket_turn && !supported[1]->socket_turn,
                  "a two-handed weapon keeps its own shoulder placement", "folded reach");
        }
        const auto arms = ReachGrips(f.pose, f.anchor, grips, torso);
        for (std::size_t side = 0; side < 2; ++side) {
            Check(arms[side].has_value(), "a very close hand still has an elbow", "folded reach");
            const auto& arm = *arms[side];
            if (!i) Check(arm.socket_turn && arm.ik.status == core::ArmIkStatus::Ok,
                          "the clavicle creates room for the wrist near the shoulder", "folded reach");
            const auto root = core::Apply(torso->clavicles.value_or(torso->spine.back()), *f.pose.sockets[side]);
            const auto socket = core::Apply(torso->shoulders, f.pose.joints[side * 3].model);
            const float radius = core::Length(arm.shoulder - root - arm.glide);
            Check(std::abs(radius - core::Length(socket - root)) < .0001f,
                  "the effective length of the clavicle remains constant even when the jacket tips", "folded reach");
            const auto elbow_step = core::Length(arm.ik.solved_elbow - prior[side]);
            const auto shoulder_step = core::Length(arm.shoulder - prior_shoulder[side]);
            Check(!i || (elbow_step < .03f && shoulder_step < .006f),
                  "the shoulder must not jump as the wrist unfolds", "folded reach", depth, elbow_step, shoulder_step);
            prior[side] = arm.ik.solved_elbow;
            prior_shoulder[side] = arm.shoulder;
        }
    }
}

void RaiseTheArmAboveTheHead() {
    Fixture f;
    f.pose.map.clavicles = {36, 6};
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto center = (f.pose.joints[0].model + f.pose.joints[3].model) * .5f;
    for (std::size_t side = 0; side < 2; ++side) {
        const auto w = f.pose.joints[3 * side + 2].model;
        f.pose.hands[side] = decima::ArmPoseSample::Hand{
            w + Vec3{0, .09f, .03f}, w + Vec3{0, .10f, 0}, w + Vec3{0, .08f, -.04f}, {}};
        f.pose.sockets[side] = center + (f.pose.joints[3 * side].model - center) * .15f;
    }
    for (float height : {1.72f, 1.78f}) {
        f.anchor.eyes.z = height;
        for (float pitch : {0.f, -45.f}) {
            const auto torso = StandUnderHead(f.pose, f.anchor, stance.Place(Nod(pitch)), 1);
            Check(torso.has_value(), "a raised arm has a trunk", "raised");
            const auto hand = Turn(0, 32, 0);
            const auto fingers = core::Rotate(hand, {0, -1, 0});
            for (std::size_t side = 0; side < 2; ++side) {
                const float out = side ? 1.f : -1.f;
                GripPoses grips;
                grips[1 - side] = stance.OverTheBody({Turn(0, 45, 0), {-out * .21f, -.30f, -.20f}});
                Vec3 elbow{}, stationary{};
                for (int i = 0; i <= 100; ++i) {
                    const auto up = -.18f + .004f * i;
                    grips[side] = stance.OverTheBody({hand, {out * .21f, up, -.28f}});
                    const auto arms = ReachGrips(f.pose, f.anchor, grips, torso);
                    Check(arms[side] && arms[1 - side], "both arms stay attached", "raised");
                    const auto& lifted = *arms[side];
                    if (i == 60) {
                        const auto wrist = f.anchor.eyes + Vec3{out * .24f, .28f + .08f * fingers.z, up - .08f * fingers.y};
                        const auto error = core::Length(lifted.ik.solved_wrist - wrist);
                        // The body's shoulders stand 43 cm under eyes at 1.78 m and behind them, so the arm itself ends just short.
                        Check(error < .0001f,
                              "the raised wrist reaches the controller", "raised", height, pitch, error);
                        Check(lifted.socket_turn && core::Length(lifted.glide) <= .05001f,
                              "the shoulder rises with a controller six centimetres above the eyes", "raised", height, pitch,
                              core::Length(lifted.glide));
                    }
                    const float step = core::Length(lifted.ik.solved_elbow - elbow);
                    Check(!i || step < .015f, "the elbow eases into full extension", "raised", height, pitch, step);
                    Check(!i || core::Length(arms[1 - side]->ik.solved_wrist - stationary) < .00001f,
                          "the opposite hand does not rise", "raised");
                    elbow = lifted.ik.solved_elbow;
                    stationary = arms[1 - side]->ik.solved_wrist;
                }
            }
        }
    }
}

void SweepAcrossTheChest() {
    Fixture f;
    f.pose.map.clavicles = {36, 6};
    f.anchor.eyes = {0, 0, 1.62f};
    for (std::size_t i = 0; i < 2; ++i) {
        const auto w = f.pose.joints[3 * i + 2].model;
        f.pose.hands[i] = decima::ArmPoseSample::Hand{
            w + Vec3{0, .09f, .03f}, w + Vec3{0, .10f, 0}, w + Vec3{0, .08f, -.04f}, {}};
    }
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto torso = StandUnderHead(f.pose, f.anchor, stance.Place(Nod(-30)), 1);
    for (std::size_t side = 0; side < 2; ++side) {
        const float out = side ? 1.f : -1.f;
        GripPoses grips;
        grips[1 - side] = stance.OverTheBody({Turn(0, 45, 0), {-out * .21f, -.30f, -.20f}});
        Vec3 previous{}, fixed{}, wrist{};
        for (int step = 0; step <= 100; ++step) {
            const float x = -.05f + .004f * step;
            grips[side] = stance.OverTheBody({Turn(0, 70, 0), {out * x, -.17f, -.21f}});
            const auto arms = ReachGrips(f.pose, f.anchor, grips, torso);
            Check(arms[0] && arms[1], "both arms are present", "sweep");
            const auto& moving = arms[side]->ik;
            const auto& still = arms[1 - side]->ik;
            // The original peak was 9.61 mm per four millimetres of controller travel.
            const float delta = core::Length(moving.solved_elbow - previous);
            Check(step == 0 || delta <= .00962f, "the shoulder adjustment must not increase the peak elbow step", "sweep", delta, x);
            Check(step == 0 || (core::Length(still.solved_elbow - fixed) < .00001f &&
                               core::Length(still.solved_wrist - wrist) < .00001f),
                  "the stationary hand and elbow do not follow a reach on the other side", "sweep");
            previous = moving.solved_elbow;
            fixed = still.solved_elbow;
            wrist = still.solved_wrist;
        }
    }
}

void SupportBindingCannotRegrabWhileClosed() {
    const Fixture fixture;
    ArmSampleTrial trial;
    const Equipment rifle{3, decima::WeaponGrip::LongGun};
    ArmPacket packet{1, 10000};
    packet.grips[1] = core::Pose{Turn(0, 90, 0), {.20f, -.32f, -.36f}};
    packet.grips[0] = core::SupportGrip(*packet.grips[1], true);
    Check(trial.Begin(packet.tick, packet.id, 1000), "begin the arms lease", "support");
    const auto sample = [&](float grip, unsigned paused) {
        packet.tick += 20;
        packet.curls[0].grip = grip;
        packet.paused = paused;
        Check(trial.Submit(packet, packet.tick) == ArmPacketReply::Accepted &&
              trial.Observe(fixture.pose, fixture.anchor, {false, true}, packet.tick, rifle),
              "the tracked arm pose is accepted", "support");
        return trial.Supporting();
    };
    Check(!sample(0, 0) && sample(1, 0), "a tracked opening and grip attaches the support", "support");
    Check(!sample(1, 1), "a lost left squeeze ends support even when its wrist is tracked", "support");
    Check(!sample(0, 1) && !sample(1, 0), "a paused zero cannot start a new support grip", "support");
    Check(!sample(0, 0) && sample(1, 0), "a real opening restores support", "support");
}

void TheChestStillMakesRoom() {
    const Fixture f;
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto chest = [&](float pitch) {
        const auto torso = StandUnderHead(f.pose, f.anchor, stance.Place(Nod(pitch)), 1);
        Check(torso.has_value(), "the trunk stands up", "chest");
        return core::Apply(torso->spine.back(), f.pose.joints[0].model * 0.5f + f.pose.joints[3].model * 0.5f);
    };
    const float back = chest(0).y - chest(-60).y;
    Check(back > 0.07f, "looking down leaves the collar in view: the chest does not move back", "chest", back);
}

}  // namespace

int main() {
    SupportBindingCannotRegrabWhileClosed();
    ForearmRollInTheRecordedStandingPose();
    ForearmRollInTheRecordedStandingPose(true);
    RecordedArmRollDuringIdleAnimation();
    LongGunProbeStaysInsideTheRecordedArmReach();
    ElbowsAreNaturalWhereverTheHeadLooks();
    TheHeadDoesNotMoveTheArms();
    TheChestStillMakesRoom();
    RaisedHandsLeaveRoomForTheElbows();
    AGripInsideTheShoulderKeepsItsBendPlane();
    LeanDownToTheCargo();
    ReachPastTheKnees();
    TheGlovesGoAsFarAsTheHands();
    BringTheHandsPastTheShoulders();
    RaiseTheArmAboveTheHead();
    SweepAcrossTheChest();
}
