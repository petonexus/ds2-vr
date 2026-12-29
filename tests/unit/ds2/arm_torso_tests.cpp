#include "ds2/arm_torso.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/stance.h"

namespace {
using namespace ds2;
using core::Vec3;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "arm torso: %s\n", why);
    std::exit(1);
}

// The eyes that fit the game's own body. For others the body is made to them first (body_lift_tests.cpp).
constexpr float kStandingView = 1.60f;

bool Near(Vec3 a, Vec3 b, float by = 0.0002f) { return core::Length(a - b) < by; }

// Turned about +Y of the tracked space, to the left, and then down.
core::Pose Head(float left, float down, Vec3 at = {}) {
    const float y = left / 2, x = -down / 2;
    return {core::Multiply({0, std::sin(y), 0, std::cos(y)}, {std::sin(x), 0, 0, std::cos(x)}), at};
}

// The same, with the eyes going along as the head turns about its neck.
core::Pose Nod(float down) {
    constexpr Vec3 neck{0, -0.1f, 0.08f};
    auto head = Head(0, down);
    head.position = neck - core::Rotate(head.orientation, neck);
    return head;
}

// The player at rest: stooped, and turned to the left about the hips. A head at {} is one of Stance::Place, 10 cm ahead of the
// eyes that are drawn, which stand 6.5 cm ahead of the hips here.
struct Fixture {
    decima::ArmPoseSample pose{{123, 80, {37, 38, 39, 7, 8, 9}}, {}};
    ArmAnchor anchor{{0, 0.165f, 1.62f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};

    Fixture() {
        pose.map.clavicles = {36, 6};
        pose.spine = {Vec3{-0.001f, -0.008f, 0.999f}, {0.009f, 0.015f, 1.064f}, {0.019f, 0.038f, 1.129f}, {0.033f, 0.066f, 1.192f}};
        pose.joints[0].model = {-0.099f, 0.227f, 1.313f};
        pose.joints[3].model = {0.232f, 0.025f, 1.329f};
    }
    Torso Stand(const core::Pose& head = {}, float part = 1) const {
        const auto torso = StandUnderHead(pose, anchor, head, part);
        Check(torso.has_value(), "the trunk of a player on foot stands up");
        return *torso;
    }
    Vec3 Left(const Torso& torso) const { return core::Apply(torso.spine.back(), pose.joints[0].model); }
    Vec3 Right(const Torso& torso) const { return core::Apply(torso.spine.back(), pose.joints[3].model); }
    Vec3 Middle(const Torso& torso) const { return Left(torso) * 0.5f + Right(torso) * 0.5f; }
};

// S018 / 044 bodyfit: eyes 1.720 m over the ground, shoulders 1.371 m, 35 cm apart, when a body has 25.
// The upright spine of this fixture reaches 1.354 m, so only a view this much lower can have its shoulders in reach.
void TheShouldersAreWithinReachOfTheEyesOnFoot() {
    Fixture f;
    f.anchor.eyes = {0, 0.165f, kStandingView};
    const auto torso = f.Stand();
    const float gap = f.anchor.eyes.z - f.Middle(torso).z;
    Check(gap <= 0.28f, "standing, the shoulders are at most 28 cm under the eyes");
    Check(gap >= 0.18f, "and not above the neck");
    for (const int joint : {0, 3}) {
        const auto shoulder = core::Apply(torso.shoulders, f.pose.joints[joint].model);
        Check(std::abs(shoulder.z - f.Middle(torso).z) < .03f, "with the same height at both");
    }
}

// Keep the shoulder joints behind the eyes when the camera is raised.
constexpr std::array kViews{kStandingView, 1.72f, kStandingView + .20f};
Fixture Live(float eyes) {
    Fixture f;  // the native pose of S045 / 043 bodymarks
    f.pose.joints[0].model = {-.089163f, .253644f, 1.307168f};
    f.pose.joints[3].model = {.241803f, .049679f, 1.336252f};
    f.pose.sockets = {Vec3{.099031f, .228759f, 1.332242f}, Vec3{.132200f, .206683f, 1.335780f}};
    f.pose.spine = {Vec3{.011190f, .009648f, .997289f}, {.019861f, .031658f, 1.063171f},
                    {.029362f, .055412f, 1.128328f}, {.042522f, .084887f, 1.190441f}};
    f.anchor.eyes = {0, 0, eyes};
    return f;
}
core::Pose Placed(core::Pose head) {
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    return stance.Place(head);
}

void TheShouldersStandBehindTheDrawnEyes() {
    for (const float eyes : kViews) {
        const auto f = Live(eyes);
        const auto torso = f.Stand(Placed({}));
        const float behind = -f.Middle(torso).y;  // the drawn eyes are over the middle of the model
        Check(behind > .08f && behind < .12f, "looking ahead, the shoulders stand 8 to 12 cm behind the eyes at any camera height");
        const auto middle = (f.pose.joints[0].model + f.pose.joints[3].model) * .5f;
        const float arms = -core::Apply(torso.shoulders, middle).y;
        Check(arms > .05f && arms < .12f, "and so do the arms, a little less where a tall view needs their reach");
        const auto sleeve = torso.clavicles.value_or(torso.spine.back());
        for (const int joint : {0, 3})
            Check(Near(core::Apply(sleeve, f.pose.joints[joint].model), core::Apply(torso.shoulders, f.pose.joints[joint].model), .05f),
                  "without pulling a sleeve off its arm");
    }
}

// Looking down should leave the collar and chest low in the field of view.
void ANodAtHisCameraHeightLeavesTheChestDown() {
    const auto f = Live(kStandingView + .20f);
    const float level = f.Middle(f.Stand(Placed({}))).y;
    float before = 0;
    for (int degrees = 0; degrees <= 85; ++degrees) {
        const float down = static_cast<float>(degrees) * .0174532925f;
        const auto torso = f.Stand(Placed(Nod(down)));
        Check(torso.collar_turn < .30f, "a look down never tips the jacket by much more than its ordinary tilt");
        Check(f.Middle(torso).y < level + .001f, "nor brings the shoulders towards the eyes");
        Check(std::abs(torso.collar_turn - before) < .03f, "and the collar moves without a step");
        before = torso.collar_turn;
        if (degrees < 55) continue;
        // The middle of the chest: 13 cm ahead of the shoulder joints and 12 under them on an upright trunk.
        const auto axis = (f.pose.joints[0].model + f.pose.joints[3].model) * .5f - f.pose.spine->front();
        const auto up = axis * (1 / core::Length(axis));
        const auto across = f.pose.joints[3].model - f.pose.joints[0].model;
        auto front = core::Cross(up, across);
        front = front * (1 / core::Length(front));
        const auto chest = core::Apply(torso.spine.back(), (f.pose.joints[0].model + f.pose.joints[3].model) * .5f + front * .13f - up * .12f);
        const auto head = Nod(down);
        const auto off = chest - (f.anchor.eyes + Vec3{0, -head.position.z, head.position.y});
        const float under = std::atan2(-off.z, off.y) - down;
        Check(under > (degrees < 60 ? .52f : .10f), "the chest stays well under the way the player looks");
    }
}

// The trunk may gain on the head while it returns to the plain target, but it never runs or jumps.
void LeaningAndBendingMoveTheTrunkSmoothly() {
    for (const float eyes : kViews) {
        const auto f = Live(eyes);
        for (const float down : {0.f, .6f, 1.f, 1.5f}) {
            for (const Vec3 way : {Vec3{0, 0, -1}, Vec3{0, -1, 0}, Vec3{0, -.7f, -.7f}, Vec3{.7f, 0, -.7f}}) {
                Vec3 jacket{}, arms{};
                for (int mm = way.y < 0 ? 0 : -200; mm <= 450; mm += 5) {
                    const auto head = Placed({Head(0, down).orientation, way * (.001f * static_cast<float>(mm))});
                    const auto torso = f.Stand(head);
                    const auto at = f.Middle(torso), hung = core::Apply(torso.shoulders, (f.pose.joints[0].model + f.pose.joints[3].model) * .5f);
                    const bool first = mm == (way.y < 0 ? 0 : -200);
                    Check(first || (Near(at, jacket, .015f) && Near(hung, arms, .015f)), "half a centimetre of the head moves the shoulders less than 1.5 cm");
                    jacket = at;
                    arms = hung;
                }
            }
        }
    }
}

// The board and the vehicles were approved with the trunk under Stance::Place. Positions from the code before this change.
void RidersKeepTheirTrunk() {
    const auto f = Live(1.72f);
    struct Pin {
        float down;
        Vec3 at, jacket, arms;
    };
    constexpr std::array kPins{
        Pin{0, {}, {.00267f, .00230f, 1.35719f}, {.00267f, .00230f, 1.35719f}},
        Pin{0, {.05f, -.30f, -.20f}, {.06495f, .27333f, 1.23654f}, {.06495f, .27333f, 1.23654f}},
        Pin{.9599311f, {}, {.00291f, -.13091f, 1.32600f}, {.00267f, .00230f, 1.35719f}},
        Pin{.9599311f, {.05f, -.30f, -.20f}, {.08253f, .16339f, 1.31502f}, {.06495f, .27333f, 1.23654f}}};
    for (const auto view : {ArmView::Board, ArmView::Vehicle}) {
        for (const auto& pin : kPins) {
            auto head = Nod(pin.down);
            head.position = head.position + pin.at;
            const auto torso = StandUnderHead(f.pose, f.anchor, Placed(head), 1, view);
            Check(torso && Near(f.Middle(*torso), pin.jacket) &&
                  Near(core::Apply(torso->shoulders, (f.pose.joints[0].model + f.pose.joints[3].model) * .5f), pin.arms),
                  "the board and the vehicles keep the trunk he approved");
        }
    }
}

// Both eyes of this head under the plane of the open collar, with the jacket as the trunk wrote it.
bool EyesUnderTheCollar(const Fixture& f, const Torso& torso, const core::Pose& head, float within) {
    const auto middle = (f.pose.joints[0].model + f.pose.joints[3].model) * .5f;
    const auto opening = (*f.pose.sockets[0] + *f.pose.sockets[1]) * .5f;
    const auto axis = (middle - f.pose.spine->front()) * (1 / core::Length(middle - f.pose.spine->front()));
    const auto& top = torso.spine.back();
    const auto model = [&](Vec3 v) { return f.anchor.right * v.x + f.anchor.up * v.y + f.anchor.back * v.z; };
    const auto center = f.anchor.eyes + model(head.position) + f.anchor.back * core::Stance::kEyeSetback;
    const auto across = model(core::Rotate(head.orientation, {1, 0, 0}));
    bool under = true;
    for (const float side : {-.0315f, .0315f})
        under = under && core::Dot(core::Rotate(top.rotation, axis), center + across * side - core::Apply(top, opening)) < -within;
    return under;
}

// 044 bodyfit: looking 55 and 72 degrees down, the jacket tipped .54 to .59 rad ("my chest points up"). With the eyes
// lowered the neck's own travel already puts them under the opening, so the jacket needs less than it did. The angle is that
// of the chest to the shoulders, which includes the room that the trunk makes by leaning back.
void ANodAtStandingHeightTipsTheChestLittle() {
    Fixture f;
    f.pose.sockets = {Vec3{.098467f, .230312f, 1.334550f}, Vec3{.131464f, .207989f, 1.338145f}};
    f.anchor.eyes = {0, 0, kStandingView};
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    for (const float pitch : {.96f, 1.257f}) {
        const auto head = stance.Place(Nod(pitch));
        const auto torso = f.Stand(head);
        const auto up = core::Rotate(core::Multiply(torso.spine.back().rotation, core::Conjugate(torso.shoulders.rotation)), {0, 0, 1});
        Check(torso.collar_turn < .02f, "a natural nod needs no extra turn of the collar");
        Check(std::atan2(-up.y, up.z) < (pitch < 1 ? .60f : .68f), "the jacket tips back less than the .69 and .77 rad of before");
        Check(EyesUnderTheCollar(f, torso, head, .005f), "and both eyes stay under the plane of the opening");
    }
}

// The player squats with the knees and the game's body follows: the hips are down and so is the head. The view is the
// same as standing, so the chest must be the same too: upright, with its collar turned from the eyes.
void WhenTheHipsFollowTheHeadTheChestIsAsUpright() {
    Fixture f;
    f.pose.sockets = {Vec3{.098467f, .230312f, 1.334550f}, Vec3{.131464f, .207989f, 1.338145f}};
    constexpr float kDown = .44f;
    for (auto& joint : *f.pose.spine) joint.z -= kDown;
    for (auto& joint : f.pose.joints) joint.model.z -= kDown;
    for (auto& socket : f.pose.sockets) socket->z -= kDown;
    f.anchor.eyes = {0, 0, kStandingView};
    const auto gaze = [&](float pitch) {
        auto head = Head(0, pitch, {0, -kDown, 0});
        constexpr Vec3 neck{0, -.1f, .08f};
        head.position = head.position + neck - core::Rotate(head.orientation, neck);
        return head;
    };
    for (const float pitch : {0.f, .96f, 1.257f}) {
        const auto head = gaze(pitch);
        const auto torso = f.Stand(head);
        Check(torso.bend < .05f, "hips that have followed the head are not a bend");
        if (pitch) Check(EyesUnderTheCollar(f, torso, head, .005f), "so the collar still turns from both eyes in a squat");
    }
    // A stick crouch lowers the view with the body and leaves the head where it was.
    auto stick = f;
    stick.anchor.eyes.z -= kDown;
    Check(stick.anchor.eyes.z - stick.Middle(stick.Stand(Head(0, 0, {0, 0, -core::Stance::kEyeSetback}))).z <= .28f, "a crouch of the stick keeps the shoulders under the eyes");
}

void SquareUnderTheHead() {
    const Fixture f;
    const auto torso = f.Stand();
    const auto across = f.Right(torso) - f.Left(torso), middle = f.Middle(torso);
    Check(across.x > 0.38f && std::abs(across.y) < 0.001f, "both shoulders face the way of the eyes");
    Check(std::abs(middle.x) < 0.02f && middle.y > -0.06f && middle.y < -0.02f, "and lie just behind them");
    Check(middle.z > 1.33f, "a straight back is taller than a bent one");
    const auto& spine = *f.pose.spine;
    Check(Near(core::Apply(torso.spine.front(), spine.front()), spine.front()), "the hips stay where the legs are");
    for (std::size_t i = 0; i + 1 < spine.size(); ++i) {
        Check(Near(core::Apply(torso.spine[i], spine[i + 1]), core::Apply(torso.spine[i + 1], spine[i + 1])), "no joint of the spine comes apart");
    }
    const auto still = f.Stand({}, 0);
    for (std::size_t i = 0; i < spine.size(); ++i) Check(Near(core::Apply(still.spine[i], spine[i]), spine[i]), "it begins at the animation");
    const float half = f.Middle(f.Stand({}, 0.5f)).y;
    Check(half < 0.1f && half > middle.y + 0.02f, "and comes up bit by bit");
}

void RollingTheVisorDoesNotTurnTheChest() {
    const Fixture f;
    for (const float side : {-.8f, 0.f, .8f}) {
        const auto head = Head(side, 1.14f);
        const auto base = f.Stand(head);
        for (const float z : {-.48f, -.32f, .32f, .48f}) {
            auto rolled = head;
            rolled.orientation = core::Multiply(head.orientation, {0, 0, std::sin(z), std::cos(z)});
            // The head rolls about the neck while the player's torso stays put.
            constexpr Vec3 neck{0, -.1f, .08f};
            rolled.position = head.position + core::Rotate(head.orientation, neck) - core::Rotate(rolled.orientation, neck);
            const auto turned = f.Stand(rolled);
            const float yaw = std::abs(std::atan2(turned.right.y, turned.right.x) - std::atan2(base.right.y, base.right.x));
            Check(yaw < .02f, "rolling the visor while looking down does not turn the waist toward a sleeve");
        }
    }
}

void FollowsTheHead() {
    const Fixture f;
    const auto facing = [&](float left) { const auto torso = f.Stand(Head(left, 0)); return std::atan2(-torso.forward.x, torso.forward.y); };
    Check(std::abs(facing(1.3f)) < 0.001f && std::abs(facing(-1.3f)) < 0.001f, "a glance to the side, as far as a neck turns, leaves the chest alone");
    Check(std::abs(facing(2.2f) - 0.8f) < 0.01f && std::abs(facing(-2.2f) + 0.8f) < 0.01f, "a farther turn takes it along");
    Check(facing(2.8f) < 1.05f, "but no farther than a waist turns");

    const auto middle = [&](const core::Pose& head) { return f.Middle(f.Stand(head)); };
    const float ahead = middle({}).y;
    Check(middle(Nod(1)).y < ahead - 0.07f, "looking down makes room to see the chest");
    Check(std::abs(middle(Nod(-0.6f)).y - ahead) < 0.005f, "looking up leaves the trunk where it is");
    const auto hang = [&](const core::Pose& head) { return core::Apply(f.Stand(head).shoulders, f.pose.joints[0].model); };
    Check(Near(hang(Nod(1)), hang({}), 0.001f) && Near(hang(Nod(-0.6f)), hang({}), 0.001f), "but the arms hang from shoulders that a nod leaves under the neck");
    Check(middle(Head(0, 0, {0, 0, -0.2f})).y > ahead + 0.12f && middle(Head(0, 0, {0.2f, 0, 0})).x > 0.12f, "the trunk leans along with the player");
    float before = facing(0);
    for (float left = 0; left < 3; left += 0.05f) {
        Check(std::abs(facing(left) - before) < 0.06f, "nothing jumps on the way around");
        before = facing(left);
    }
    Check(std::abs(facing(0) - std::atan2(-f.Stand(Head(0, 1.57f)).forward.x, f.Stand(Head(0, 1.57f)).forward.y)) < 0.01f,
          "a head that looks straight down still has a front");
}

// Where a shoulder is from the eyes, along the way the head looks: right, up and ahead.
Vec3 FromTheEyes(const Fixture& f, const core::Pose& head, Vec3 shoulder) {
    const auto model = [&](Vec3 v) { return f.anchor.right * v.x + f.anchor.up * v.y + f.anchor.back * v.z; };
    const auto turned = [&](Vec3 v) { return model(core::Rotate(head.orientation, v)); };
    const auto off = shoulder - (f.anchor.eyes + model(head.position));
    return {core::Dot(off, turned({1, 0, 0})), core::Dot(off, turned({0, 1, 0})), core::Dot(off, turned({0, 0, -1}))};
}

void KeepsTheCollarOutOfView() {
    const Fixture f;
    const auto tilt = [&](const core::Pose& head) {
        const auto torso = f.Stand(head);
        const auto chest = torso.spine.back();
        const auto up = core::Rotate(core::Multiply(chest.rotation, core::Conjugate(torso.shoulders.rotation)), {0, 0, 1});
        return std::atan2(-up.y, up.z);
    };
    const auto nod = Nod(1.23f);
    Fixture unknown;
    unknown.pose.map.clavicles.fill(-1);
    Check(!unknown.Stand(nod).clavicles, "leave an unfamiliar shoulder chain as it was");
    Check(!f.Stand(Head(0, 1.2f, {0, -0.55f, -0.32f})).clavicles, "leave a crouching player's jacket alone");
    Check(tilt(nod) > 0.48f && tilt(nod) < 0.79f, "show the front of the chest when looking down into the collar");
    Check(tilt(Head(1.2f, 1.23f)) < 0.40f, "a glance at the shoulder must not bring the sleeve into the lens");
    Check(std::abs(tilt(Nod(-0.6f)) - tilt({})) < 0.001f, "leave the collar still while looking above the horizon");
    const auto torso = f.Stand(nod);
    const auto chest = f.pose.spine->back();
    Check(Near(core::Apply(torso.spine[2], chest), core::Apply(torso.spine.back(), chest)), "the last joint stays on the spine");
    Check(Near(core::Apply(f.Stand(nod, 0).spine.back(), {0, 0, 1}), {0, 0, 1}), "no extra rotation at the start of the blend");
    Check(Near(core::Apply(torso.shoulders, f.pose.joints[3].model), core::Apply(f.Stand().shoulders, f.pose.joints[3].model)),
          "the hand still hangs from the shoulder under the neck");
    for (float a = 0.01f; a < 1.58f; a += 0.01f) {
        Check(std::abs(tilt(Nod(a)) - tilt(Nod(a - 0.01f))) < 0.025f, "blend in while nodding without a step");
        Check(std::abs(tilt(Head(a, 1.2f)) - tilt(Head(a - 0.01f, 1.2f))) < 0.025f, "blend out while turning aside without a step");
    }
}

void SleeveFollowsTheArm() {
    const Fixture f;
    constexpr Vec3 neck{0, -0.1f, 0.08f};
    const auto rest = f.Stand();
    for (const float side : {-1.2f, 0.f, 1.2f}) {
        for (const float pitch : {0.5f, 0.9f, 1.2f}) {
            auto glance = Head(side, pitch);
            glance.position = neck - core::Rotate(glance.orientation, neck);
            const auto torso = f.Stand(glance);
            const auto sleeve = torso.clavicles.value_or(torso.spine.back());
            for (const int joint : {0, 3}) {
                const auto at = f.pose.joints[joint].model;
                const auto shoulder = core::Apply(torso.shoulders, at);
                Check(Near(shoulder, core::Apply(rest.shoulders, at), .001f), "the shoulder under the neck stays put");
                Check(Near(shoulder, core::Apply(sleeve, at), .05f), "no long stretch from a sleeve to its tracked shoulder");
            }
            const auto chest = f.pose.spine->back();
            Check(Near(core::Apply(torso.spine.back(), chest), core::Apply(sleeve, chest), .05f),
                  "the correction still leaves the sleeve close to the jacket");
        }
    }
}

void SidewaysCollar() {
    const Fixture f;
    constexpr Vec3 neck{0, -0.1f, 0.08f};
    const auto rest = f.Stand();
    const auto retreat = [&](float side) {
        auto glance = Head(side, .523599f);
        glance.position = neck - core::Rotate(glance.orientation, neck);
        const auto torso = f.Stand(glance);
        for (const int joint : {0, 3}) {
            const auto at = f.pose.joints[joint].model;
            Check(Near(core::Apply(torso.shoulders, at), core::Apply(rest.shoulders, at), .001f),
                  "relieving the jacket leaves both arm origins fixed");
        }
        for (std::size_t i = 1; i < torso.spine.size(); ++i) {
            const auto at = (*f.pose.spine)[i];
            Check(Near(core::Apply(torso.spine[i - 1], at), core::Apply(torso.spine[i], at)),
                  "the spine stays connected during a sideways nod");
        }
        return f.Middle(rest).y - f.Middle(torso).y;
    };
    for (const float direction : {-1.f, 1.f}) {
        const float wide = retreat(direction * .95f);
        const float middle = retreat(direction * 1.173f);
        const float side = retreat(direction * 1.3962634f);
        Check(wide > .04f && middle < wide && side < middle && side > wide * .40f && side < wide * .62f,
              "ease the jacket gradually to about half the usual retreat at an 80 degree glance");
    }
}

void ShowsTheShoulderToTheSide() {
    Fixture f;
    f.anchor.eyes = {0, 0.065f, kStandingView};
    // The head turns about its neck, 10 cm under the eyes and 8 cm behind them, and the neutral eyes are 10 cm ahead of the
    // game's camera (core::Stance).
    const auto look = [&](float left, float down) {
        auto head = Head(left, down, {0, 0, -0.1f});
        head.position = head.position + Vec3{0, -0.1f, 0.08f} - core::Rotate(head.orientation, {0, -0.1f, 0.08f});
        return head;
    };
    constexpr float kOutside = 1.376f, kBelow = 1.428f;  // tangents of the simulator's lens: 54 degrees out and 55 down
    for (const float side : {1.0f, -1.0f}) {
        const auto head = look(side * 1.4f, 0.52f);  // 80 degrees to one side and 30 down
        const auto torso = f.Stand(head);
        const auto near = FromTheEyes(f, head, side > 0 ? f.Left(torso) : f.Right(torso));
        Check(near.z > 0.1f && std::abs(near.x) < kOutside * near.z && -near.y < kBelow * near.z,
              "looking aside and a little down, the shoulder on that side is inside the lens");
    }
}

void NoFlipUnderTheHips() {
    Fixture f;
    const auto hips = f.pose.spine->front();
    f.anchor.eyes = {hips.x, hips.y, kStandingView};
    // The head and spine line up while the player bends low. A millimetre of noise must not flip the trunk.
    Vec3 previous{};
    for (int mm = -5; mm <= 5; ++mm) {
        const auto torso = f.Stand(Head(0, 0, {0, -0.8f, -0.1f + 0.001f * mm}));
        Check(torso.up.z > 0, "a low head directly over the hips never turns the torso upside down");
        Check(mm == -5 || core::Length(torso.up - previous) < 0.1f, "the trunk does not flip as the low head passes over the hips");
        previous = torso.up;
    }
}

void ShouldersStayBehindTheEyesInADeepBend() {
    Fixture f;
    f.anchor.eyes = {0, 0, kStandingView};
    for (auto& joint : *f.pose.spine) joint.z -= 0.44f;
    for (auto& joint : f.pose.joints) joint.model.z -= 0.44f;
    const auto head = Head(0, 1.2f, {0, -0.90f, -0.42f});
    const auto torso = f.Stand(head);
    const float eye_forward = -head.position.z - core::Stance::kEyeSetback;
    Check(f.Middle(torso).y <= eye_forward - 0.10f + 0.001f, "the deep bend must leave the shoulder centre behind the actual eyes");
    const auto board = StandUnderHead(f.pose, f.anchor, head, 1, ArmView::Board);
    Check(board && f.Middle(*board).y > eye_forward - 0.10f + 0.001f, "the board keeps its original torso geometry");
    const auto vehicle = StandUnderHead(f.pose, f.anchor, head, 1, ArmView::Vehicle);
    Check(vehicle && Near(f.Middle(*vehicle), f.Middle(*board)), "a driver lowering the headset into a seat keeps the rider geometry");
    for (float side : {-.06f, 0.f, .06f}) {
        auto aside = head;
        aside.position.x = side;
        const auto unadjusted = StandUnderHead(f.pose, f.anchor, aside, 1, ArmView::Board);
        Check(unadjusted && std::abs(f.Middle(*unadjusted).x - f.Middle(f.Stand(aside)).x) < .003f,  // 2.7 mm at the lower view, 2 before
              "an adjustment for clearance in front cannot throw the torso to one side");
    }
    const auto& spine = *f.pose.spine;
    Check(Near(core::Apply(torso.spine.front(), spine.front()), spine.front()), "the hips remain attached to the legs");
    for (std::size_t i = 0; i + 1 < spine.size(); ++i)
        Check(Near(core::Apply(torso.spine[i], spine[i + 1]), core::Apply(torso.spine[i + 1], spine[i + 1])),
              "the crouched spine chain keeps its segment lengths");
}

void BothEyesClearTheJacketOnAShallowLook() {
    Fixture f;
    f.anchor.eyes = {0, 0, kStandingView};
    constexpr float degrees = .0174532925f;
    for (const float down : {30.f, 45.f, 60.f}) {
        for (const float yaw : {0.f, -30.f, 30.f, -60.f, 60.f}) {
            for (const float side : {-.16f, 0.f, .16f}) {
                for (const float depth : {.30f, .50f, .56f, .68f, .84f}) {
                    for (const float front : {.18f, .26f, .34f}) {
                        const auto head = Head(yaw * degrees, down * degrees, {side, -depth, -front});
                        const auto torso = f.Stand(head);
                        // The closest of the two eyes along the chest's forward axis at the measured IPD.
                        const float eye = front - core::Stance::kEyeSetback - .029285f * std::abs(std::sin(yaw * degrees));
                        Check(f.Middle(torso).y < eye, "the jacket centre stays behind both eyes while leaning and looking aside");
                        for (const int joint : {0, 3}) {
                            const auto at = f.pose.joints[joint].model;
                            const auto sleeve = torso.clavicles.value_or(torso.spine.back());
                            Check(Near(core::Apply(sleeve, at), core::Apply(torso.shoulders, at), .05f),
                                  "leaning over the cargo never pulls the sleeves off the shoulders");
                        }
                    }
                }
            }
        }
    }
}

void NoSocketJumpWhenTheJacketRelaxes() {
    Fixture f;
    f.anchor.eyes = {0, 0, kStandingView};
    const auto middle = (f.pose.joints[0].model + f.pose.joints[3].model) * .5f;
    Vec3 previous{};
    for (int cm = 17; cm <= 30; ++cm) {
        const auto head = Head(0, 1.5707963f, {0, -.01f * cm, -.18f});
        const auto torso = f.Stand(head);
        const auto shoulder = core::Apply(torso.shoulders, middle);
        Check(cm == 17 || Near(shoulder, previous, .02f), "a one-centimetre descent does not snap the sleeves");
        previous = shoulder;
    }
    for (const float sign : {1.f, -1.f}) {
        const auto head = Head(sign * 1.047198f, .523599f, {-sign * .16f, -.15f, -.18f});
        const auto shoulder = core::Apply(f.Stand(head).shoulders, middle);
        Check(shoulder.y < .18f - core::Stance::kEyeSetback, "a sideways look at thirty degrees keeps the shoulders behind the head");
        for (int cm = 45; cm < 65; ++cm) {
            const auto low = Head(sign * 1.047198f, 1.047198f, {-sign * .16f, -.01f * cm, -.18f});
            const auto at = core::Apply(f.Stand(low).shoulders, middle);
            Check(cm == 45 || Near(at, previous, .03f), "both shoulders ease into a deep reach past the hip");
            previous = at;
        }
    }
}

void NodAtTheTrackedOrigin() {
    Fixture f;
    f.anchor.eyes = {0, 0, kStandingView};
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto rest = f.Stand(stance.Place(Nod(0)));
    for (const float radians : {.52f, .78f, 1.047198f, 1.4f}) {
        const auto lowered = f.Stand(stance.Place(Nod(radians)));
        for (const int joint : {0, 3}) {
            const auto at = f.pose.joints[joint].model;
            Check(Near(core::Apply(rest.shoulders, at), core::Apply(lowered.shoulders, at), .0001f),
                  "a nod at a fixed neck cannot push a stationary wrist to its reach limit");
        }
    }
}

void FoldWithoutRollingAClavicleOver() {
    Fixture f;
    f.anchor.eyes = {0, 0, kStandingView};
    const auto middle = (f.pose.joints[0].model + f.pose.joints[3].model) * .5f;
    const auto carried = middle - f.pose.spine->back();
    for (const float front : {.42f, .50f}) {
        Vec3 last{};
        for (int cm = 15; cm <= 64; ++cm) {
            const auto torso = f.Stand(Head(0, 1.5707963f, {0, -.01f * cm, -front}));
            const auto link = core::Rotate(torso.spine.back().rotation, carried);
            Check(cm == 15 || core::Length(link - last) < .14f * core::Length(carried),
                  "the upper spine should not snap while the head moves down a centimetre");
            last = link;
            Check(core::Rotate(torso.shoulders.rotation, {0, 0, 1}).z > 0, "the shoulder frame stays upright in a forward fold");
        }
    }
}

void CheckCollar(Fixture f, ArmView view, Vec3 foot) {
    const auto middle = (f.pose.joints[0].model + f.pose.joints[3].model) * .5f;
    const auto opening = (*f.pose.sockets[0] + *f.pose.sockets[1]) * .5f;
    const auto axis = (middle - foot) * (1 / core::Length(middle - foot));
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    for (const float upper : {.13f, .147f, .16f}) {
        const auto rise = middle - axis * upper - foot;
        f.pose.spine = {foot, foot + rise * (1.f / 3), foot + rise * (2.f / 3), foot + rise};
        auto old = f.pose;
        old.sockets = {};
        for (const float pitch : {0.f, .96f, 1.257f, 1.54f}) {
            const auto head = stance.Place(Head(0, pitch));
            const auto body = StandUnderHead(f.pose, f.anchor, head, 1, view);
            const auto prior = StandUnderHead(old, f.anchor, head, 1, view);
            Check(body && prior, "the player still has a torso");
            const auto& top = body->spine.back();
            const auto& raw = *f.pose.spine;
            for (std::size_t i = 1; i < raw.size(); ++i)
                Check(Near(core::Apply(body->spine[i - 1], raw[i]), core::Apply(body->spine[i], raw[i])),
                      "turning the jacket never separates the spine");
            for (const auto point : {f.pose.joints[0].model, f.pose.joints[3].model}) {
                Check(Near(core::Apply(prior->shoulders, point), core::Apply(body->shoulders, point)),
                      "the jacket cannot move the two tracked arms");
                Check(Near(core::Apply(prior->clavicles.value_or(prior->spine.back()), point),
                           core::Apply(body->clavicles.value_or(top), point)), "the aligned sleeves stay in place");
            }
            if (!pitch) {
                Check(Near(core::Apply(top, opening), core::Apply(prior->spine.back(), opening)),
                      "the jacket does not move when looking ahead");
                continue;
            }
            if (view == ArmView::Board) {
                Check(body->collar_turn == 0 && body->rider_weight == 1, "the riding pose keeps its ordinary jacket");
                Check(Near(core::Apply(top, opening), core::Apply(prior->spine.back(), opening)),
                      "on the board a nod cannot feed a second chest turn into the neck");
                continue;
            }
            const auto normal = core::Rotate(top.rotation, axis);
            const auto rim = core::Apply(top, opening);
            const auto carried = core::Apply(body->clavicles.value_or(top), opening);
            Check(core::Length(carried - rim) < .18f, "a collar hinge must not span a full clavicle");
            for (float side : {-.0315f, .0315f}) {
                const auto eye = f.anchor.eyes + f.anchor.right * side;
                Check(core::Dot(normal, eye - rim) < 0, "the open plane of the collar faces away from both eyes");
            }
        }
    }
}

void CollarTurnsAwayFromBothEyes() {
    // B1 / 004 and 092, parked_72. Native sockets, arms, and the view in the player's frame.
    // The earlier captures did not include the spine. Bracket its upper link on an articulated fixture.
    Fixture f;
    f.pose.joints[0].model = {.055774f, .345035f, 1.102114f};
    f.pose.joints[3].model = {.345070f, .069972f, 1.122492f};
    f.pose.sockets = {Vec3{.221164f, .255079f, 1.067171f}, Vec3{.250039f, .227482f, 1.069324f}};
    f.anchor = {{.12510f, .40517f, 1.50895f}, {.99674f, -.00915f, -.08018f},
                {.07981f, .25850f, .96271f}, {.01192f, -.96597f, .25839f}};
    CheckCollar(f, ArmView::Board, {0, 0, .83f});

    f.pose.joints[0].model = {-.089473f, .257229f, 1.309840f};
    f.pose.joints[3].model = {.241337f, .051219f, 1.340029f};
    f.pose.sockets = {Vec3{.098467f, .230312f, 1.334550f}, Vec3{.131464f, .207989f, 1.338145f}};
    f.anchor = {{0, 0, 1.8101f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    CheckCollar(f, ArmView::OnFoot, {-.001f, -.008f, .999f});
}

void RolledGazeKeepsBothEyesClear() {
    // S045 / 043 bodymarks. Native spine, joints and sockets at two downward looks.
    // Vary the tracked yaw, roll and offset from those poses without changing the native skeleton.
    Fixture f;
    f.anchor = {{0, 0, 1.8101f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto check = [&](float pitch) {
        const auto middle = (f.pose.joints[0].model + f.pose.joints[3].model) * .5f;
        const auto opening = (*f.pose.sockets[0] + *f.pose.sockets[1]) * .5f;
        const auto slope = middle - f.pose.spine->front();
        const auto axis = slope * (1 / core::Length(slope));
        const auto model = [&](Vec3 v) { return f.anchor.right * v.x + f.anchor.up * v.y + f.anchor.back * v.z; };
        auto bare = f.pose;
        bare.sockets = {};
        for (float side : {-1.f, 1.f}) {
            for (float roll : {-0.2617994f, 0.f, 0.2617994f}) {
                for (const auto offset : {Vec3{}, Vec3{-side * .08f, .04f, -.06f}}) {
                    auto head = Head(side * .5235988f, pitch, offset);
                    head.orientation = core::Multiply(head.orientation, {0, 0, std::sin(roll / 2), std::cos(roll / 2)});
                    const auto body = f.Stand(stance.Place(head));
                    const auto plain = StandUnderHead(bare, f.anchor, stance.Place(head), 1);
                    const auto& top = body.spine.back();
                    const auto rim = core::Apply(top, opening);
                    const auto normal = core::Rotate(top.rotation, axis);
                    const auto center = f.anchor.eyes + model(offset);
                    const auto across = model(core::Rotate(head.orientation, {1, 0, 0}));
                    for (const float eye : {-.036f, .036f})
                        Check(core::Dot(normal, center + across * eye - rim) < -.005f,
                              "a sideways roll over a lowered gaze cannot expose the collar to either eye");
                    Check(core::Length(core::Apply(body.clavicles.value_or(top), opening) - rim) < .18f,
                          "rolling the head must not stretch the collar a whole clavicle away from the sleeve");
                    for (const int i : {0, 3}) {
                        const auto at = f.pose.joints[i].model;
                        Check(plain && Near(core::Apply(plain->shoulders, at), core::Apply(body.shoulders, at)),
                              "turning the rolled collar leaves tracked shoulders alone");
                    }
                }
            }
        }
    };
    f.pose.joints[0].model = {-.092058f, .248961f, 1.331487f};
    f.pose.joints[3].model = {.237666f, .037535f, 1.351328f};
    f.pose.sockets = {Vec3{.095903f, .217856f, 1.350683f}, Vec3{.128543f, .194865f, 1.353157f}};
    f.pose.spine = {Vec3{.004471f, .016357f, 1.004233f}, {.013821f, .036587f, 1.070590f},
                    {.024731f, .058991f, 1.136005f}, {.037513f, .083967f, 1.200136f}};
    check(.9599311f);
    f.pose.joints[0].model = {-.089163f, .253644f, 1.307168f};
    f.pose.joints[3].model = {.241803f, .049679f, 1.336252f};
    f.pose.sockets = {Vec3{.099031f, .228759f, 1.332242f}, Vec3{.132200f, .206683f, 1.335780f}};
    f.pose.spine = {Vec3{.011190f, .009648f, .997289f}, {.019861f, .031658f, 1.063171f},
                    {.029362f, .055412f, 1.128328f}, {.042522f, .084887f, 1.190441f}};
    check(1.2566371f);
}

void BoardNodKeepsTheAnimatedNeck() {
    // S045 / 010 parked_72. Measured native joints and the neutral view in model space.
    Fixture f;
    f.pose.joints[0].model = {.054420f, .339136f, 1.132073f};
    f.pose.joints[3].model = {.322708f, .046884f, 1.171587f};
    f.pose.sockets = {Vec3{.216712f, .240286f, 1.108516f}, Vec3{.243643f, .210990f, 1.112578f}};
    f.pose.spine = {Vec3{.006123f, .005027f, .853837f}, {.033557f, .028030f, .913988f},
                    {.062447f, .057076f, .970748f}, {.098006f, .091611f, 1.020174f}};
    f.anchor = {{.115670f, .401843f, 1.415418f}, {.996617f, .002612f, -.082186f},
                {.078373f, .272270f, .959020f}, {.024881f, -.962225f, .271141f}};
    auto ordinary = f.pose;
    ordinary.sockets = {};
    core::Stance stance;
    stance.Update(core::Pose{}, 0, 0, 0);
    const auto opening = (*f.pose.sockets[0] + *f.pose.sockets[1]) * .5f;
    for (float pitch : {0.f, .96f, 1.257f}) {
        const auto head = stance.Place(Head(0, pitch));
        for (float part : {.5f, 1.f}) {
            const auto jacket = StandUnderHead(f.pose, f.anchor, head, part, ArmView::Board);
            const auto baseline = StandUnderHead(ordinary, f.anchor, head, part, ArmView::Board);
            Check(jacket && baseline, "keep the riding torso during the nod");
            Check(jacket->collar_turn == 0 && jacket->rider_weight == part, "keep the articulated riding shoulders");
            if (pitch > 0 && part == 1.f) {
                const auto up = core::Rotate(core::Multiply(jacket->spine.back().rotation, core::Conjugate(jacket->shoulders.rotation)), {0, 0, 1});
                Check(std::atan2(-up.y, up.z) > .58f, "the board keeps the original jacket tip: its eyes did not come down with the view on foot");
            }
            const auto& top = jacket->spine.back();
            const auto& expected = baseline->spine.back();
            for (const auto point : {opening, f.anchor.eyes, f.pose.spine->back()})
                Check(Near(core::Apply(top, point), core::Apply(expected, point)),
                      "the second collar hinge must not move the riding neck or its eye offset");
        }
    }
}

void LeavesOthersAlone() {
    Fixture f;
    auto far = f.anchor;
    far.eyes = {0, -2.5f, 1.8f};
    Check(!StandUnderHead(f.pose, far, {}, 1), "a camera behind the body is not its head");
    // The game's own pick-up bends the body half a metre down for a moment while the eyes stay: still the body's head.
    auto bent = f.pose;
    for (auto& joint : bent.joints) joint.model.z -= 0.5f;
    for (auto& joint : *bent.spine) joint.z -= 0.5f;
    Check(OnShoulders(bent, f.anchor) && StandUnderHead(bent, f.anchor, {}, 1), "eyes over shoulders bent half a metre down are still its head");
    f.pose.spine.reset();
    Check(!StandUnderHead(f.pose, f.anchor, {}, 1), "a spine without names stays as it is");
}

}  // namespace

int main() {
    TheShouldersAreWithinReachOfTheEyesOnFoot();
    TheShouldersStandBehindTheDrawnEyes();
    ANodAtHisCameraHeightLeavesTheChestDown();
    LeaningAndBendingMoveTheTrunkSmoothly();
    RidersKeepTheirTrunk();
    ANodAtStandingHeightTipsTheChestLittle();
    WhenTheHipsFollowTheHeadTheChestIsAsUpright();
    SquareUnderTheHead();
    FollowsTheHead();
    RollingTheVisorDoesNotTurnTheChest();
    KeepsTheCollarOutOfView();
    SleeveFollowsTheArm();
    SidewaysCollar();
    ShowsTheShoulderToTheSide();
    NoFlipUnderTheHips();
    ShouldersStayBehindTheEyesInADeepBend();
    BothEyesClearTheJacketOnAShallowLook();
    NoSocketJumpWhenTheJacketRelaxes();
    NodAtTheTrackedOrigin();
    FoldWithoutRollingAClavicleOver();
    CollarTurnsAwayFromBothEyes();
    RolledGazeKeepsBothEyesClear();
    BoardNodKeepsTheAnimatedNeck();
    LeavesOthersAlone();
}
