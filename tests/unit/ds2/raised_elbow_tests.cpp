// A person's arm poses against the elbows ds2 gives them, from nothing but the head and the two hands.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/stance.h"
#include "ds2/arm_retarget.h"
#include "ds2/arm_torso.h"

namespace {
using namespace ds2;
using core::Vec3;

constexpr float kDegrees = 57.2957795f, kUpper = .284f, kForearm = .241f;  // the body's bones

void Check(bool ok, const char* what, const char* pose, float a = 0, float b = 0) {
    if (ok) return;
    std::fprintf(stderr, "raised elbow: %s: %s (%.4f, %.4f)\n", pose, what, a, b);
    std::exit(1);
}

Vec3 Unit(Vec3 v) { return v * (1 / core::Length(v)); }

// The wrist from the shoulder, the way the elbow points and the way the palm faces, all as outward, ahead and up.
struct Person {
    const char* name;
    Vec3 wrist, elbow, palm;
};

Vec3 Wrist(const Person& p) { return Unit(p.wrist) * std::min(core::Length(p.wrist), kUpper + kForearm - .002f); }

// Where the player's own elbow is.
Vec3 Elbow(const Person& p) {
    const auto wrist = Wrist(p), axis = Unit(wrist);
    const float d = core::Length(wrist), along = (d * d + kUpper * kUpper - kForearm * kForearm) / (2 * d);
    return axis * along + Unit(p.elbow - axis * core::Dot(p.elbow, axis)) * std::sqrt(std::max(0.f, kUpper * kUpper - along * along));
}

// What tracking sends for it: a straight wrist, with the controller leaning `hold` degrees in the fist. `bend` bends the wrist.
core::Pose Grip(const Person& p, std::size_t side, Vec3 from_eyes, float hold = 20, float bend = 0) {
    const float out = side ? 1.f : -1.f;
    const auto turn = [](Vec3 a, Vec3 b, float degrees) { return a * std::cos(degrees / kDegrees) + b * std::sin(degrees / kDegrees); };
    auto along = Unit(Wrist(p) - Elbow(p));
    auto facing = Unit(p.palm - along * core::Dot(p.palm, along));
    const auto straight = along;
    along = turn(along, facing * -1.f, bend);
    facing = turn(facing, straight, bend);
    const auto model = [&](Vec3 v) { return Vec3{v.x * out, v.y, v.z}; };
    const auto a = model(along), n = model(facing), thumb = side ? core::Cross(a, n) : core::Cross(n, a);
    const auto fingers = turn(a, thumb * -1.f, hold), top = turn(thumb, a, hold);
    const auto palm = from_eyes + model(Wrist(p)) + fingers * .08f + n * .03f;
    const auto tracked = [](Vec3 v) { return Vec3{v.x, v.z, -v.y}; };
    const auto y = tracked(fingers) * -1.f, z = tracked(top) * -1.f;
    return {core::FromAxes(core::Cross(y, z), y, z), tracked(palm)};
}

// The animated pose of simulator run S045/043.
decima::ArmPoseSample Animation() {
    decima::ArmPoseSample pose{{123, 80, {37, 38, 39, 7, 8, 9}}, {}};
    pose.map.clavicles = {36, 6};
    pose.joints[0].model = {-.089163f, .253644f, 1.307168f};
    pose.joints[3].model = {.241803f, .049679f, 1.336252f};
    const std::array<Vec3, 2> upper{Vec3{-.143f, -.011f, -.245f}, Vec3{.123f, -.111f, -.231f}};
    const std::array<Vec3, 2> forearm{Vec3{.113f, .152f, -.151f}, Vec3{.020f, .221f, -.095f}};
    for (std::size_t side = 0; side < 2; ++side) {
        pose.joints[3 * side + 1].model = pose.joints[3 * side].model + upper[side];
        const auto wrist = pose.joints[3 * side + 2].model = pose.joints[3 * side + 1].model + forearm[side];
        pose.hands[side] = decima::ArmPoseSample::Hand{wrist + Vec3{0, .09f, .03f}, wrist + Vec3{0, .10f, 0}, wrist + Vec3{0, .08f, -.04f}, {}};
    }
    pose.sockets = {Vec3{.099031f, .228759f, 1.332242f}, Vec3{.132200f, .206683f, 1.335780f}};
    pose.spine = {Vec3{.011190f, .009648f, .997289f}, {.019861f, .031658f, 1.063171f}, {.029362f, .055412f, 1.128328f}, {.042522f, .084887f, 1.190441f}};
    return pose;
}

struct Body {
    decima::ArmPoseSample pose = Animation();
    ArmAnchor anchor;
    std::optional<Torso> torso;
    std::array<Vec3, 2> shoulders;

    explicit Body(float eyes) : anchor{{0, 0, eyes}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}} {
        core::Stance stance;
        stance.Update(core::Pose{}, 0, 0, 0);
        torso = StandUnderHead(pose, anchor, stance.Place({}), 1);
        Check(torso.has_value(), "the trunk stands", "level");
        for (std::size_t side = 0; side < 2; ++side) shoulders[side] = core::Apply(torso->shoulders, pose.joints[3 * side].model);
    }

    core::Pose Tracked(const Person& p, std::size_t side, float hold = 20, float bend = 0) const {
        return Grip(p, side, shoulders[side] - anchor.eyes, hold, bend);
    }

    struct Arm {
        Vec3 elbow, reach;  // from the shoulder: outward, ahead, up
        Vec3 wrist;
        float upper;  // the length of the upper arm that is drawn
    };
    Arm Solve(std::size_t side, const core::Pose& grip, bool fingers = true) const {
        auto native = pose;
        if (!fingers) native.hands = {};
        GripPoses grips;
        grips[side] = grip;
        const auto arms = ReachGrips(native, anchor, grips, torso, false, {true, true});
        Check(arms[side].has_value(), "a tracked hand has an arm", "any");
        const float out = side ? 1.f : -1.f;
        const auto seen = [&](Vec3 v) { return Vec3{v.x * out, v.y, v.z}; };
        const auto& arm = *arms[side];
        return {seen(arm.ik.solved_elbow - arm.shoulder), seen(arm.ik.solved_wrist - arm.shoulder), arm.ik.solved_wrist,
                core::Length(arm.ik.solved_elbow - arm.ik.solved_shoulder)};
    }
};

// How far round the line from the shoulder to the wrist one elbow is from the other, in degrees.
float Swivel(Vec3 a, Vec3 b, Vec3 reach) {
    const auto axis = Unit(reach);
    a = a - axis * core::Dot(a, axis);
    b = b - axis * core::Dot(b, axis);
    return std::atan2(core::Length(core::Cross(a, b)), core::Dot(a, b)) * kDegrees;
}

constexpr Person kFront{"in front, palm in", {0, .35f, -.20f}, {.15f, 0, -1}, {-1, 0, 0}};
constexpr Person kTray{"tray, palm up", {0, .35f, -.20f}, {.05f, 0, -1}, {0, 0, 1}};
constexpr Person kChest{"at the chest, palm down, elbow out", {-.10f, .28f, -.10f}, {1, 0, -.05f}, {0, 0, -1}};
constexpr Person kRaised{"elbows raised", {-.05f, .27f, 0}, {1, 0, .25f}, {0, 0, -1}};
constexpr Person kBoxer{"boxer", {-.05f, .22f, .05f}, {.25f, 0, -1}, {-1, 0, 0}};
constexpr Person kUp{"reaching up", {.08f, .15f, .42f}, {1, .7f, 0}, {0, 1, 0}};
constexpr Person kTrigger{"rifle, trigger hand", {-.06f, .24f, .02f}, {.7f, 0, -.7f}, {-1, 0, 0}};
constexpr Person kForeEnd{"rifle, fore-end hand", {-.16f, .42f, .02f}, {.15f, 0, -1}, {-.4f, 0, 1}};
constexpr Person kSide{"down at the side", {.06f, .05f, -.50f}, {.2f, -1, 0}, {-1, 0, 0}};
constexpr Person kBehind{"behind the back", {0, -.20f, -.36f}, {.7f, -1, 0}, {0, -1, 0}};
constexpr Person kHip{"hand on the hip", {.08f, .02f, -.36f}, {1, -.6f, 0}, {-1, 0, 0}};
constexpr Person kPeople[]{kFront, kTray, kChest, kRaised, kBoxer, kUp, kTrigger, kForeEnd, kSide, kBehind, kHip};

// Both views he plays in: the ordinary height and the +20 cm he asked for.
constexpr float kViews[]{1.60f, 1.80f};

void TheElbowIsWhereAPersonHasIt() {
    struct Limit {
        const Person& person;
        float swivel, up;  // the most degrees around the arm, and metres of height
    };
    constexpr Limit kLimits[]{{kFront, 21, .03f}, {kTray, 5, .01f}, {kChest, 21, .07f}, {kRaised, 25, .09f}, {kBoxer, 33, .05f}, {kUp, 24, .02f},
                              {kTrigger, 8, .03f}, {kForeEnd, 5, .02f}, {kSide, 9, .01f}, {kBehind, 12, .02f}, {kHip, 36, .03f}};
    for (const float eyes : kViews) {
        const Body body(eyes);
        for (const auto& limit : kLimits) {
            for (const std::size_t side : {0, 1}) {
                const auto arm = body.Solve(side, body.Tracked(limit.person, side));
                const auto person = Elbow(limit.person);
                const float swivel = Swivel(arm.elbow, person, arm.reach);
                Check(swivel < limit.swivel && std::abs(arm.elbow.z - person.z) < limit.up, "the elbow is where a person has it",
                      limit.person.name, swivel, arm.elbow.z - person.z);
            }
        }
        for (const std::size_t side : {0, 1}) {
            const auto raised = body.Solve(side, body.Tracked(kRaised, side)).elbow, resting = body.Solve(side, body.Tracked(kFront, side)).elbow;
            Check(raised.z > resting.z + .18f && raised.z > -.05f, "raised elbows come up to the shoulders", kRaised.name, raised.z, resting.z);
        }
    }
}

// The hands stay where they are and only the elbows swing up, as he did: 0 hangs, 90 is level with the shoulder.
Person Swung(float degrees) {
    const float s = std::sin(degrees / kDegrees), c = std::cos(degrees / kDegrees);
    return {"elbow swinging up", {-.05f, .27f, -.02f}, {s, 0, -c}, {-c, 0, -s}};
}

void SamsElbowFollowsHisElbowUp() {
    for (const float eyes : kViews) {
        const Body body(eyes);
        for (const std::size_t side : {0, 1}) {
            for (const float hold : {0.f, 20.f, 35.f}) {
                const auto start = body.Solve(side, body.Tracked(Swung(0), side, hold));
                auto before = start;
                for (float degrees = 1; degrees <= 100; ++degrees) {
                    const auto now = body.Solve(side, body.Tracked(Swung(degrees), side, hold));
                    Check(now.elbow.z > before.elbow.z - .0002f, "the elbow never drops while his rises", "swing", degrees, now.elbow.z - before.elbow.z);
                    Check(core::Length(now.elbow - before.elbow) < .006f, "and never jumps", "swing", degrees, core::Length(now.elbow - before.elbow));
                    before = now;
                }
                Check(before.elbow.z > start.elbow.z + (hold < 10 ? .045f : .13f), "raising the elbow raises the body's", "swing", hold, before.elbow.z - start.elbow.z);
                Check(core::Length(before.wrist - start.wrist) < .002f, "with the hand where it was", "swing", core::Length(before.wrist - start.wrist));
            }
        }
    }
}

void NoMovementMakesTheElbowJump() {
    constexpr int kSteps = 200;
    int movements = 0;
    for (const float eyes : kViews) {
        const Body body(eyes);
        for (const auto& from : kPeople) for (const auto& to : kPeople) {
            if (&from == &to) continue;
            const auto between = [&](float t) {
                return Person{"moving", from.wrist * (1 - t) + to.wrist * t, from.elbow * (1 - t) + to.elbow * t, from.palm * (1 - t) + to.palm * t};
            };
            // No one passes a hand through the shoulder itself, or a palm along its own forearm.
            bool possible = true;
            for (int i = 0; i <= kSteps; ++i) {
                const auto p = between(float(i) / kSteps);
                const auto along = Unit(Wrist(p) - Elbow(p));
                possible = possible && core::Length(p.wrist) > .15f && core::Length(p.palm - along * core::Dot(p.palm, along)) > .2f;
            }
            if (!possible) continue;
            ++movements;
            for (const std::size_t side : {0, 1}) for (const bool fingers : {true, false}) for (const float bend : {-30.f, 0.f, 30.f}) {
                Vec3 elbow{}, wrist{};
                core::Quat turn{};
                for (int i = 0; i <= kSteps; ++i) {
                    const auto grip = body.Tracked(between(float(i) / kSteps), side, 20, bend);
                    const auto now = body.Solve(side, grip, fingers);
                    if (i) {
                        // A radian of the hand counts as 12 cm of it.
                        const auto& q = grip.orientation;
                        const float turned = 2 * std::acos(std::min(1.f, std::abs(q.x * turn.x + q.y * turn.y + q.z * turn.z + q.w * turn.w)));
                        const float hand = core::Length(now.wrist - wrist) + .12f * turned, step = core::Length(now.elbow - elbow);
                        Check(step < .004f + 3 * hand, "the elbow keeps pace with the hand", to.name, step, hand);
                    }
                    elbow = now.elbow;
                    wrist = now.wrist;
                    turn = grip.orientation;
                }
            }
        }
    }
    Check(movements > 120, "most pairs of poses are a movement", "moving", float(movements));
}

// Straight arms, and hands farther than the arms reach.
void TheLimitsOfReach() {
    const Body body(1.80f);
    for (const std::size_t side : {0, 1}) for (const auto& p : kPeople) {
        const auto grip = body.Tracked(p, side);
        const auto centre = body.shoulders[side] - body.anchor.eyes;
        const Vec3 pivot{centre.x, centre.z, -centre.y};
        Vec3 before{};
        for (int i = 0; i <= 200; ++i) {
            const float far = 1 + .005f * i;
            const auto arm = body.Solve(side, {grip.orientation, pivot + (grip.position - pivot) * far});
            const auto now = arm.elbow;
            const float whole = core::Length(grip.position - pivot) * far + .10f;  // the wrist is at most this far
            Check(std::isfinite(now.x) && std::abs(arm.upper - kUpper) < .001f, "the upper arm never grows", p.name, far, arm.upper);
            Check(core::Length(now) < kUpper + std::max(.02f, whole - kUpper - kForearm),
                  "and leaves the shoulder no farther than the hand asks", p.name, far, core::Length(now));
            Check(!i || core::Length(now - before) < .035f, "the elbow does not snap as the arm runs out", p.name, far, core::Length(now - before));
            before = now;
        }
    }
}

// A wrist may point anywhere, also where no wrist can.
void AnyHandDirectionIsSteady() {
    const Body body(1.80f);
    for (const std::size_t side : {0, 1}) for (const auto& p : {kFront, kChest, kTray, kForeEnd, kBehind, kHip, kUp}) {
        const auto grip = body.Tracked(p, side);
        for (const auto axis : {Vec3{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, Unit({1, 1, 0}), Unit({1, 0, -1}), Unit({0, 1, 1}), Unit({1, -1, 1})}) {
            Vec3 before{};
            for (int degrees = -70; degrees <= 70; ++degrees) {
                const float half = degrees / kDegrees / 2;
                const core::Quat turn{axis.x * std::sin(half), axis.y * std::sin(half), axis.z * std::sin(half), std::cos(half)};
                const auto now = body.Solve(side, {core::Multiply(turn, grip.orientation), grip.position}).elbow;
                Check(degrees == -70 || core::Length(now - before) < .02f, "a degree of the wrist moves the elbow little", p.name, float(degrees),
                      core::Length(now - before));
                before = now;
            }
        }
    }
}

// The left arm is the right one in a mirror, whatever the animation's own stoop.
void BothArmsAreMirrored() {
    for (const float eyes : kViews) {
        Body body(eyes);
        // Mirror the right arm's animation, so only the solver can tell the two apart.
        const auto mirror = [](Vec3 v) { return Vec3{-v.x, v.y, v.z}; };
        for (std::size_t i = 0; i < 3; ++i) body.pose.joints[i].model = mirror(body.pose.joints[3 + i].model);
        const auto& hand = *body.pose.hands[1];
        body.pose.hands[0] = decima::ArmPoseSample::Hand{mirror(hand.index), mirror(hand.middle), mirror(hand.little), {}};
        body.pose.sockets = {};
        for (auto& v : *body.pose.spine) v.x = 0;
        body.torso->shoulders = {};
        body.torso->right = {1, 0, 0};
        body.torso->forward = {0, 1, 0};
        body.torso->up = {0, 0, 1};
        for (std::size_t side = 0; side < 2; ++side) body.shoulders[side] = body.pose.joints[3 * side].model;
        for (const auto& p : kPeople) {
            const auto left = body.Solve(0, body.Tracked(p, 0)).elbow, right = body.Solve(1, body.Tracked(p, 1)).elbow;
            Check(core::Length(left - right) < .0005f, "both elbows rise alike", p.name, core::Length(left - right));
        }
    }
}

}  // namespace

int main() {
    TheElbowIsWhereAPersonHasIt();
    SamsElbowFollowsHisElbowUp();
    NoMovementMakesTheElbowJump();
    TheLimitsOfReach();
    AnyHandDirectionIsSteady();
    BothArmsAreMirrored();
}
