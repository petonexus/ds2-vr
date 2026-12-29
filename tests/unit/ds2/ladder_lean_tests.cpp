// On a ladder that leans away the bars come within reach of the drawn arms, the hips stay out of them and the view stays level. In
// S036/013 the ladder leaned 47 degrees, its bars were 95 cm from the eyes and the gloves stopped 34 to 45 cm short.
#include "ds2/ladder_lean.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>

#include "core/stance.h"
#include "ds2/arm_retarget.h"
#include "ds2/arm_torso.h"
#include "ds2/body_lift.h"

namespace {
using namespace ds2;
using core::Vec3;

constexpr float kDegree = .0174532925f;
constexpr float kBarOut = .02f;  // the bars lie this far behind the plane that the game climbs by

void Check(bool ok, const char* why, float at = 0, float value = 0) {
    if (ok) return;
    std::fprintf(stderr, "ladder lean: %s (%.1f: %.3f)\n", why, at, value);
    std::exit(1);
}

// Somewhere in the world, facing this many degrees to the left of its second axis.
decima::BodyFrame Facing(float left, std::array<double, 3> at = {753.2, -542.0, 993.4}) {
    const float a = left * kDegree;
    return {at, {std::cos(a), std::sin(a), 0}, {-std::sin(a), std::cos(a), 0}, {0, 0, 1}};
}
Vec3 InWorld(const decima::BodyFrame& body, Vec3 v) { return body.right * v.x + body.forward * v.y + body.up * v.z; }
std::array<double, 3> Moved(std::array<double, 3> at, Vec3 by) { return {at[0] + by.x, at[1] + by.y, at[2] + by.z}; }
float Apart(const std::array<double, 3>& a, const std::array<double, 3>& b) {
    return static_cast<float>(std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]));
}

// Where the body stood on the leaning ladder of trial 013. The nearer a ladder is to upright, the more the feet hang before it.
float RootOff(float degrees) { return -.25f + .55f * (degrees - 47) / 43; }

// A ladder this steep that the player has before them, eight metres up it.
decima::LadderPlace Ladder(float degrees, const decima::BodyFrame& body, float root) {
    const float a = degrees * kDegree;
    const Vec3 out{0, -std::sin(a), std::cos(a)}, up{0, std::cos(a), std::sin(a)};
    decima::LadderPlace ladder{};
    ladder.frame = {Moved(body.position, InWorld(body, out * -root - up * 8.f)), InWorld(body, {-1, 0, 0}), InWorld(body, out), InWorld(body, up)};
    ladder.length = 9.7f;
    ladder.rung = .28f;
    return ladder;
}
decima::LadderPlace Ladder(float degrees, const decima::BodyFrame& body) { return Ladder(degrees, body, RootOff(degrees)); }

decima::ViewFrustum Upright(const decima::BodyFrame& body, float standing) {
    decima::ViewFrustum view{};
    view.position = Moved(body.position, {0, 0, standing});
    view.axis_forward = {body.forward.x, body.forward.y, 0};
    view.axis_right = {body.right.x, body.right.y, 0};
    view.axis_up = {0, 0, 1};
    return view;
}

// The standing body of S044/005 leaning with the ladder, one boot level with the root and the other a rung up. No pose
// of the game on a ladder was recorded, so where the hips and the boots are is made up.
decima::ArmPoseSample Climber(float degrees, const Rungs& rungs) {
    decima::ArmPoseSample p{{123, 80, {37, 38, 39, 7, 8, 9}}, {}};
    p.map.clavicles = {36, 6};
    const std::array<Vec3, 6> joints{Vec3{-.116134f, .236772f, 1.28477f}, {-.264298f, .206159f, 1.044482f}, {-.151377f, .345314f, .882374f},
                                     {.214181f, .033583f, 1.311358f}, {.337662f, -.0823f, 1.083326f}, {.356281f, .133778f, .976918f}};
    const std::array<Vec3, 4> spine{Vec3{-.01564f, -.006143f, .975051f}, {-.006984f, .016003f, 1.040889f},
                                    {.002393f, .039641f, 1.106106f}, {.015602f, .069139f, 1.168198f}};
    const Vec3 low = spine[0] - Vec3{0, .004f, .03f};
    const float a = (90 - degrees) * kDegree;
    const auto hips = rungs.normal * (.33f - rungs.root) + rungs.up * .62f;
    const auto put = [&](Vec3 at) {
        const auto v = at - low;
        return hips + Vec3{v.x, v.y * std::cos(a) + v.z * std::sin(a), v.z * std::cos(a) - v.y * std::sin(a)};
    };
    for (std::size_t i = 0; i < 6; ++i) p.joints[i].model = p.joints[i].from_local = put(joints[i]);
    p.sockets = {put({.072248f, .213206f, 1.309746f}), put({.105484f, .191215f, 1.313176f})};
    p.spine = std::array{put(spine[0]), put(spine[1]), put(spine[2]), put(spine[3])};
    for (std::size_t s = 0; s < 2; ++s) {
        const auto w = joints[3 * s + 2];
        p.hands[s] = decima::ArmPoseSample::Hand{put(w + Vec3{.02f, .09f, -.03f}), put(w + Vec3{0, .09f, -.05f}), put(w + Vec3{-.02f, .07f, -.06f}), {}};
    }
    decima::ArmPoseSample::Legs legs{hips, {}};
    const float level = (.09f - rungs.normal.z * (.10f - rungs.root)) / rungs.up.z;
    for (std::size_t s = 0; s < 2; ++s) {
        const float side = s ? .09f : -.09f, thigh = .43f, shin = .42f;
        const auto hip = hips + Vec3{side, 0, -.04f};
        const auto boot = rungs.normal * (.10f - rungs.root) + rungs.up * (level + (s ? .25f : 0.f)) + Vec3{side, 0, 0};
        const float span = std::min(core::Length(boot - hip), (thigh + shin) * .998f);
        const auto line = (boot - hip) * (1 / core::Length(boot - hip));
        const float along = (thigh * thigh - shin * shin + span * span) / (2 * span);
        const auto bend = rungs.normal - line * core::Dot(rungs.normal, line);
        legs.joints[s] = {hip, hip + line * along + bend * (std::sqrt(std::max(thigh * thigh - along * along, 0.f)) / core::Length(bend)), hip + line * span};
    }
    p.legs = legs;
    return p;
}

struct Body {
    float hips = 0, shoulders = 0;  // metres off the ladder
    Vec3 middle, hip;               // of the shoulders
    std::array<float, 2> leg{};     // how many times its own length it is drawn
    std::array<float, 2> miss{};    // metres from the bar to the glove that should hold it
    std::array<float, 2> arm{};     // how many times its own length that arm is drawn
};

// From the eyes and a head to the joints that are written, with both hands on the ladder this far under the eyes.
Body See(const decima::ArmPoseSample& pose, Vec3 eyes, float standing, const Rungs& ladder, bool keeps_off, core::Pose tracked = {},
         float under = .4f) {
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto head = stance.Place(tracked);
    const ArmAnchor anchor{eyes, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    const auto lift = LiftBody(pose, anchor, head, SizeFor(standing), 1, {}, keeps_off ? std::optional(ladder) : std::nullopt);
    Check(lift.has_value(), "the body follows the eyes");
    const auto lifted = Lifted(pose, *lift);
    const auto torso = StandUnderHead(lifted, anchor, head, 1, ArmView::OnFoot, {}, 1);
    Check(torso.has_value(), "and its trunk stands");
    Body body;
    body.middle = core::Apply(torso->shoulders, (lifted.joints[0].model + lifted.joints[3].model) * .5f);
    body.hip = core::Apply(lift->lower.hips, pose.legs->hips);
    body.hips = ladder.Off(body.hip);
    body.shoulders = ladder.Off(body.middle);

    // A fist on a bar has its thumb inward and its knuckles ahead and up.
    const float height = eyes.z - under;
    const float ahead = -(ladder.normal.z * height + ladder.root + kBarOut) / ladder.normal.y;
    GripPoses grips;
    std::array<Vec3, 2> wrists;
    for (std::size_t s = 0; s < 2; ++s) {
        const float out = s ? 1.f : -1.f;
        const Vec3 bar{out * .12f, ahead, height}, fingers{0, .8f, .6f}, thumb{-out, 0, 0}, palm{0, .6f, -.8f};
        const auto seen = [](Vec3 v) { return Vec3{v.x, v.z, -v.y}; };  // from the model to the axes of the eyes
        const auto y = seen(fingers * -1.f), z = seen(thumb * -1.f);
        grips[s] = core::Pose{core::FromAxes(core::Cross(y, z), y, z), seen(bar - eyes)};
        wrists[s] = bar - fingers * kPalmAlong - palm * kPalmOff;
    }
    const auto arms = ReachGrips(lifted, anchor, grips, torso, false, {true, true});
    for (std::size_t s = 0; s < 2; ++s) {
        Check(arms[s].has_value(), "both arms are drawn");
        body.miss[s] = core::Length(core::Apply(FromNative(arms[s]->ik.hand, lift->chest()), pose.joints[3 * s + 2].model) - wrists[s]);
        const auto& ik = arms[s]->ik;
        const auto* const bones = &lifted.joints[3 * s];
        body.arm[s] = (core::Length(ik.solved_elbow - arms[s]->shoulder) + core::Length(ik.solved_wrist - ik.solved_elbow)) /
                      (core::Length(bones[1].model - bones[0].model) + core::Length(bones[2].model - bones[1].model));
        const auto& native = pose.legs->joints[s];
        const auto& moves = lift->lower.legs[s];
        const auto hip = core::Apply(moves[0], native[0]), knee = core::Apply(moves[1], native[1]), ankle = core::Apply(moves[2], native[2]);
        Check(core::Length(ankle - native[2]) < .001f, "the boots stay on the rungs where the animation has them");
        body.leg[s] = (core::Length(knee - hip) + core::Length(ankle - knee)) /
                      (core::Length(native[1] - native[0]) + core::Length(native[2] - native[1]));
    }
    return body;
}

Vec3 EyesOn(const decima::LadderPlace& ladder, const decima::BodyFrame& body, float standing) {
    return body.Point(LadderEyes().Follow(Upright(body, standing), ladder, body, 1, true).position);
}

void TheGlovesReachTheBars() {
    const auto body = Facing(-160);
    for (const float degrees : {47.f, 55.f, 65.f, 75.f, 90.f}) {
        const auto ladder = Ladder(degrees, body);
        const auto rungs = RungsBefore(ladder, body);
        Check(rungs.has_value(), "he has the ladder before him", degrees);
        const auto pose = Climber(degrees, *rungs);
        for (const float standing : {1.62f, 1.72f, 1.86f}) {
            const auto eyes = EyesOn(ladder, body, standing);
            for (const float under : {.25f, .40f, .55f}) {
                const auto seen = See(pose, eyes, standing, *rungs, true, {}, under);
                Check(std::max(seen.miss[0], seen.miss[1]) < .01f, "a glove does not reach the bar", degrees, std::max(seen.miss[0], seen.miss[1]));
                Check(std::max(seen.arm[0], seen.arm[1]) < 1.02f, "the arm is drawn out to the bar", degrees, std::max(seen.arm[0], seen.arm[1]));
                Check(std::max(seen.leg[0], seen.leg[1]) < 1.27f, "the legs are drawn too long", degrees, std::max(seen.leg[0], seen.leg[1]));
            }
        }
    }
    // As it was: the view upright over the feet.
    const auto ladder = Ladder(47, body);
    const auto rungs = *RungsBefore(ladder, body);
    const auto before = See(Climber(47, rungs), {0, 0, 1.72f}, 1.72f, rungs, false);
    // An arm grows to the player's hand (#2), so the glove gets there from here too, at 1.59 times the length of the arm.
    Check(std::min(before.arm[0], before.arm[1]) > 1.4f, "the test sees the bars of trial 013 out of the arm's own reach", 47, before.arm[0]);
}

void TheEyesGoStraightToTheLadderAndStayLevel() {
    for (const float left : {-160.f, 0.f, 75.f}) {
        const auto body = Facing(left);
        for (float degrees = 35; degrees <= 90; degrees += 5) {
            const auto ladder = Ladder(degrees, body);
            const auto upright = Upright(body, 1.72f);
            const auto view = LadderEyes().Follow(upright, ladder, body, 1, true);
            const auto rungs = *RungsBefore(ladder, body);
            const auto moved = body.Point(view.position) - body.Point(upright.position);
            const float off = rungs.Off(body.Point(view.position)) + kBarOut;
            Check(off > .34f && off < .52f, "an arm's length from the bars, and no bar in the face", degrees, off);
            Check(core::Length(moved - rungs.normal * core::Dot(moved, rungs.normal)) < .001f, "by the shortest way", degrees);
            Check(core::Length(moved) < .75f && moved.z < .03f, "and never far, or up", degrees, core::Length(moved));
            Check(view.axis_forward == upright.axis_forward && view.axis_up == upright.axis_up && view.axis_right == upright.axis_right,
                  "the view stays level and does not turn", degrees);
        }
    }
    // Trial 013: 95 cm before, and the upright body stands in the way of nothing.
    const auto body = Facing(-160);
    const float moved = Apart(LadderEyes().Follow(Upright(body, 1.72f), Ladder(47, body), body, 1, true).position, Upright(body, 1.72f).position);
    Check(moved > .45f && moved < .55f, "on the ladder of trial 013 the view moves by half a metre", 47, moved);
}

// A ladder can also lean sideways.
void ALadderThatLeansToOneSideIsClimbedInItsMiddle() {
    for (const float left : {-160.f, 0.f, 75.f}) for (const float aside : {-20.f, -13.f, 5.f, 13.f}) {
        const auto body = Facing(left);
        auto ladder = Ladder(63, body);
        const float c = std::cos(aside * kDegree), s = std::sin(aside * kDegree);
        const auto right = ladder.frame.right, up = ladder.frame.up;
        ladder.frame.right = right * c - up * s;  // turned about the way out of it, with its top to one side
        ladder.frame.up = up * c + right * s;
        ladder.frame.position = Moved(body.position, ladder.frame.up * -8.f + ladder.frame.forward * -RootOff(63));
        const auto upright = Upright(body, 1.62f);
        const auto middle = [&](const std::array<double, 3>& at) {
            return static_cast<float>((at[0] - ladder.frame.position[0]) * ladder.frame.right.x + (at[1] - ladder.frame.position[1]) * ladder.frame.right.y +
                                      (at[2] - ladder.frame.position[2]) * ladder.frame.right.z);
        };
        if (std::abs(aside) == 13) Check(std::abs(middle(upright.position)) > .3f, "the test has the rungs beside upright eyes", aside, middle(upright.position));
        const auto view = LadderEyes().Follow(upright, ladder, body, 1, true);
        Check(std::abs(middle(view.position)) < .001f, "the eyes are over the middle of the rungs", aside, middle(view.position));
        const auto rungs = *RungsBefore(ladder, body);
        Check(std::abs(rungs.Off(body.Point(view.position)) - EyesOffRungs(rungs.normal)) < .001f, "and as far from them as on any ladder", aside);
        Check(view.axis_up == upright.axis_up && view.axis_right == upright.axis_right, "and the view stays level", aside);
        Check(std::abs(view.position[2] - upright.position[2]) < .25, "and about as high", aside);
    }
    const auto body = Facing(0);
    auto ladder = Ladder(63, body);
    ladder.frame.right = {.6f, 0, .8f};
    Check(core::Length(ToTheClimb(ladder, body, Upright(body, 1.62f).position)) == 0, "a ladder on its side moves nobody");
}

void WhileHeClimbsTheBarsStayAsFar() {
    const auto start = Facing(20);
    const auto ladder = Ladder(47, start);
    LadderEyes eyes;
    double now = 5;
    for (int i = 0; i < 400; ++i, now += .011) {
        const float up = .4f * static_cast<float>(i) / 90, sway = .02f * std::sin(static_cast<float>(i) * .2f);
        auto body = start;
        body.position = Moved(start.position, ladder.frame.up * up + ladder.frame.forward * sway + body.right * sway);
        const auto view = eyes.Follow(Upright(body, 1.72f), ladder, body, now, true);
        const auto rungs = *RungsBefore(ladder, body);
        Check(std::abs(rungs.Off(body.Point(view.position)) - EyesOffRungs(rungs.normal)) < .001f, "the sway of the body off the ladder is not seen");
        Check(std::abs(core::Dot(body.Point(view.position), rungs.up) - 1.72f * rungs.up.z) < .001f, "and he goes up with it");
    }
}

void GettingOnAndOffIsSmooth() {
    const auto body = Facing(100);
    const auto ladder = Ladder(47, body);
    const auto upright = Upright(body, 1.72f);
    LadderEyes eyes;
    double now = 10;
    auto last = eyes.Follow(upright, {}, body, now, true).position;
    Check(last == upright.position, "off a ladder the view stays where it is");
    float fastest = 0;
    const auto run = [&](const std::optional<decima::LadderPlace>& on, int frames) {
        for (int i = 0; i < frames; ++i) {
            const auto at = eyes.Follow(upright, on, body, now += .011, true).position;
            fastest = std::max(fastest, Apart(at, last));
            last = at;
        }
    };
    run(ladder, 1);
    Check(Apart(last, upright.position) < .001f, "it starts softly");
    run(ladder, 79);
    const auto there = LadderEyes().Follow(upright, ladder, body, 1, true).position;
    Check(Apart(last, there) < .001f, "it is there within a second");
    run({}, 30);
    Check(Apart(last, there) > .05f && Apart(last, upright.position) > .05f, "on the way back");
    run(ladder, 40);
    Check(Apart(last, there) < .001f, "and to the ladder again");
    run({}, 80);
    Check(last == upright.position, "and off it");
    Check(fastest < .012f, "without a jump: metres in a frame", 0, fastest);

    // The game shows its own camera for more than a second when he gets on, with or without word of the ladder.
    for (int i = 0; i < 110; ++i) eyes.Follow(upright, i > 40 ? std::optional(ladder) : std::nullopt, body, now += .011, false);
    Check(Apart(eyes.Follow(upright, ladder, body, now += .011, true).position, there) < .001f, "nothing moves once the player sees again");
}

// The body that far ahead of where the made-up climber has it, with its boots on the same rungs.
decima::ArmPoseSample Ahead(decima::ArmPoseSample pose, float ahead) {
    const Vec3 by{0, ahead, 0};
    for (auto& joint : pose.joints) joint.model = joint.model + by;
    for (auto& joint : *pose.spine) joint = joint + by;
    for (auto& socket : pose.sockets) socket = *socket + by;
    for (auto& hand : pose.hands) for (auto* at : {&hand->index, &hand->middle, &hand->little}) *at = *at + by;
    pose.legs->hips = pose.legs->hips + by;
    for (auto& leg : pose.legs->joints) for (std::size_t i = 0; i < 2; ++i) leg[i] = leg[i] + by;
    return pose;
}

void TheHipsKeepOffTheRungs() {
    const auto nod = [](float down, Vec3 at = {}) {
        const float x = -down * kDegree / 2;
        core::Pose head{{std::sin(x), 0, 0, std::cos(x)}, {}};
        head.position = kNeckFromEyes - core::Rotate(head.orientation, kNeckFromEyes) + at;
        return head;
    };
    const auto body = Facing(0);
    bool stood_in_it = false;
    for (const float degrees : {47.f, 55.f, 65.f, 75.f, 90.f}) {
        const auto ladder = Ladder(degrees, body);
        const auto rungs = *RungsBefore(ladder, body);
        const auto eyes = EyesOn(ladder, body, 1.72f);
        for (const float ahead : {0.f, .12f, .25f}) {
            const auto pose = Ahead(Climber(degrees, rungs), ahead);
            for (const auto& head : {nod(0), nod(35), nod(70), nod(0, {0, 0, -.12f}), nod(20, {.15f, -.05f, 0})}) {
                const auto seen = See(pose, eyes, 1.72f, rungs, true, head), loose = See(pose, eyes, 1.72f, rungs, false, head);
                Check(seen.hips > .26f, "the hips are in the ladder", degrees, seen.hips);
                Check(std::max(seen.miss[0], seen.miss[1]) < .01f, "and the gloves still reach the bars", degrees, std::max(seen.miss[0], seen.miss[1]));
                if (head.orientation.w == 1)
                    Check(core::Length(seen.middle - loose.middle) < .05f, "the trunk leans under the same shoulders", degrees, core::Length(seen.middle - loose.middle));
                stood_in_it |= loose.hips < .18f;
            }
        }
    }
    Check(stood_in_it, "the test sees hips that stand in the ladder");
}

void NothingJumpsWhereverTheHeadGoes() {
    const auto body = Facing(0);
    for (const float degrees : {47.f, 60.f, 90.f}) {
        const auto ladder = Ladder(degrees, body);
        const auto rungs = *RungsBefore(ladder, body);
        const auto pose = Ahead(Climber(degrees, rungs), .2f);
        const auto eyes = EyesOn(ladder, body, 1.72f);
        std::optional<Vec3> last;
        for (float back = .5f; back > -.35f; back -= .005f) {  // from half a metre behind the ladder's place into the rungs
            const auto seen = See(pose, eyes, 1.72f, rungs, true, {{}, {0, 0, back}});
            if (last) Check(core::Length(seen.hip - *last) < .03f, "the hips jump under a head that moves by half a centimetre", degrees, core::Length(seen.hip - *last));
            last = seen.hip;
        }
    }
}

// The game moves the body's root as it begins to go over the top: 89 cm up in one frame of 20 ms and 21 in the next, with the view
// after it by 68 and 9 (S052/005, 47.68 s). Later in the same way over he fell at 7 m/s.
void GoingOverTheTopTheViewComesAfterTheBody() {
    const auto body = Facing(203);
    const auto ladder = Ladder(75, body);
    auto view = Upright(body, 1.39f);
    LadderEyes eyes;
    double now = 10;
    for (int i = 0; i < 100; ++i) eyes.Follow(view, ladder, body, now += .02, true);
    auto last = eyes.Follow(view, ladder, body, now += .02, true).position;
    float fastest = 0;
    const auto step = [&](Vec3 by) {
        view.position = Moved(view.position, by);
        const auto at = eyes.Follow(view, {}, body, now += .02, true).position;
        fastest = std::max(fastest, Apart(at, last));
        last = at;
    };
    LadderEyes unmoved = eyes;  // the same way off the ladder with no leap in it
    auto still = view;
    double then = now;
    step({0, .005f, .684f});
    step({.022f, -.151f, .093f});
    step({.041f, -.087f, -.022f});
    for (int i = 0; i < 4; ++i) step({.005f, -.015f, .006f});
    Check(fastest < .075f, "no frame moves the view by more than the hurry of a climber", 0, fastest);
    for (int i = 0; i < 30; ++i) step({0, 0, .02f});
    still.position = view.position;
    std::array<double, 3> there{};
    for (int i = 0; i < 37; ++i) there = unmoved.Follow(still, {}, body, then += .02, true).position;
    Check(Apart(last, there) < .02f, "within three quarters of a second it is where it belongs", 0, Apart(last, there));
    for (int i = 0; i < 20; ++i) step({0, 0, .02f});
    const auto from = view.position;
    for (int i = 0; i < 10; ++i) step({0, 0, -.14f});
    Check(Apart(last, view.position) < .01f && Apart(view.position, from) > 1.3f, "a fall after it is not held back", 0, Apart(last, view.position));

    // What nobody sees, and another place, are there at once.
    for (const bool seen : {false, true}) {
        LadderEyes other;
        auto at = Upright(body, 1.39f);
        double time = 10;
        for (int i = 0; i < 100; ++i) other.Follow(at, ladder, body, time += .02, true);
        at.position = Moved(at.position, {0, 0, seen ? 3.f : .7f});
        other.Follow(at, {}, body, time += .02, seen);
        const auto want = at.position[2];
        const auto got = other.Follow(at, {}, body, time += .02, true).position[2];
        Check(std::abs(got - want) < .12, seen ? "a leap of metres is another place" : "nobody sees the leap behind a flat picture", 0, static_cast<float>(got - want));
    }
}

void OnlyALadderBeforeThePlayerMovesHim() {
    const auto body = Facing(30);
    const auto upright = Upright(body, 1.72f);
    const auto stays = [&](const std::optional<decima::LadderPlace>& ladder, const std::optional<decima::BodyFrame>& stands, const char* why) {
        Check(LadderEyes().Follow(upright, ladder, stands, 1, true).position == upright.position, why);
    };
    stays({}, body, "no ladder");
    stays(Ladder(47, body), {}, "no body");
    stays(Ladder(47, body), Facing(30 + 163), "at the top he still has his back to it");
    stays(Ladder(47, body), Facing(30 + 100), "nor sideways");
    stays(Ladder(20, body), body, "a ladder that lies on the ground");
    stays(Ladder(110, body), body, "the lower side of one");
    Check(RungsBefore(Ladder(47, body), Facing(30 + 40)).has_value(), "but at an angle he has it before him");
}

}  // namespace

int main() {
    TheGlovesReachTheBars();
    TheEyesGoStraightToTheLadderAndStayLevel();
    ALadderThatLeansToOneSideIsClimbedInItsMiddle();
    WhileHeClimbsTheBarsStayAsFar();
    GettingOnAndOffIsSmooth();
    TheHipsKeepOffTheRungs();
    NothingJumpsWhereverTheHeadGoes();
    GoingOverTheTopTheViewComesAfterTheBody();
    OnlyALadderBeforeThePlayerMovesHim();
}
