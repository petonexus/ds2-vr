#include "core/arm_ik.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {

using core::ArmIkInput;
using core::ArmIkResult;
using core::ArmIkStatus;
using core::Quat;
using core::Vec3;

void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        std::exit(1);
    }
}

float Dist(Vec3 a, Vec3 b) { return core::Length(a - b); }
bool Near(Vec3 a, Vec3 b, float tolerance = 1e-4f) { return Dist(a, b) < tolerance; }

// A made-up arm, in metres: a little bent, like one held ready.
constexpr Vec3 kShoulder{0.20f, 1.40f, 0.00f};
constexpr Vec3 kElbow{0.28f, 1.15f, 0.10f};
constexpr Vec3 kWrist{0.30f, 0.95f, -0.12f};
// The same arm hanging straight down: both bones at full stretch.
constexpr Vec3 kStraightElbow{0.20f, 1.10f, 0.00f};
constexpr Vec3 kStraightWrist{0.20f, 0.80f, 0.00f};

ArmIkInput Base() {
    ArmIkInput in;
    in.shoulder = kShoulder;
    in.elbow = kElbow;
    in.wrist = kWrist;
    in.target_wrist = kWrist;
    in.pole = {0.45f, 1.20f, 0.40f};  // the elbow bends out and back
    return in;
}

Quat About(Vec3 axis, float degrees) {
    const float half = degrees * 3.14159265f / 360.0f;
    return {axis.x * std::sin(half), axis.y * std::sin(half), axis.z * std::sin(half), std::cos(half)};
}

void TestReachableTarget() {
    ArmIkInput in = Base();
    in.target_wrist = {0.35f, 1.25f, -0.30f};  // the hand raised in front
    const ArmIkResult r = core::SolveArmIk(in);
    Require(r.status == ArmIkStatus::Ok, "a reachable target solves");
    Require(Near(r.solved_wrist, in.target_wrist), "the wrist reaches the target");
    Require(std::fabs(Dist(r.solved_elbow, kShoulder) - Dist(kElbow, kShoulder)) < 1e-4f,
        "the upper arm keeps its length");
    Require(std::fabs(Dist(r.solved_wrist, r.solved_elbow) - Dist(kWrist, kElbow)) < 1e-4f,
        "the forearm keeps its length");

    // The moves carry the joints exactly where the solver says.
    Require(Near(core::Apply(r.upper, kShoulder), kShoulder), "the shoulder stays");
    Require(Near(core::Apply(r.upper, kElbow), r.solved_elbow), "the upper arm's move carries the elbow");
    Require(Near(core::Apply(r.forearm, kElbow), r.solved_elbow), "the forearm turns about the elbow");
    Require(Near(core::Apply(r.forearm, kWrist), r.solved_wrist), "the forearm's move carries the wrist");
    Require(Near(core::Apply(r.hand, kWrist), r.solved_wrist), "the hand's move carries the wrist");

    // A fingertip keeps its distance to the wrist: the hand is rigid.
    const Vec3 tip{0.36f, 0.85f, -0.14f};
    Require(std::fabs(Dist(core::Apply(r.hand, tip), r.solved_wrist) - Dist(tip, kWrist)) < 1e-4f,
        "the fingers follow rigidly");

    // The elbow is on the pole's side of the line from the shoulder to the wrist, in the plane of the three.
    const Vec3 axis = (in.target_wrist - kShoulder) * (1.0f / Dist(in.target_wrist, kShoulder));
    const Vec3 elbow_side = (r.solved_elbow - kShoulder) - axis * Dot(r.solved_elbow - kShoulder, axis);
    const Vec3 pole_side = (in.pole - kShoulder) - axis * Dot(in.pole - kShoulder, axis);
    Require(Dot(elbow_side, pole_side) > 0.999f * core::Length(elbow_side) * core::Length(pole_side),
            "the elbow bends toward the pole");

    // Each move is rigid: it changes no distance.
    const Vec3 p{0.0f, 0.0f, 0.0f}, q{0.1f, 0.2f, 0.3f};
    for (const core::RigidMove* move : {&r.upper, &r.forearm, &r.hand}) {
        Require(std::fabs(Dist(core::Apply(*move, p), core::Apply(*move, q)) - Dist(p, q)) < 1e-4f, "a move is rigid");
    }

    // With the hand not driven it follows the forearm.
    const Vec3 near_wrist = kWrist + Vec3{0.02f, -0.05f, 0.03f};
    Require(Near(core::Apply(r.hand, near_wrist), core::Apply(r.forearm, near_wrist)),
        "an undriven hand follows the forearm");
}

void TestFixedPoint() {
    ArmIkInput in = Base();
    in.target_wrist = in.wrist;
    in.pole = in.elbow;  // bend toward where the elbow is
    const ArmIkResult r = core::SolveArmIk(in);
    Require(r.status == ArmIkStatus::Ok, "the current pose solves");
    Require(Near(r.solved_elbow, in.elbow, 1e-3f) && Near(r.solved_wrist, in.wrist, 1e-3f),
        "the current pose stays where it is");
    const Vec3 point{0.33f, 0.90f, -0.15f};
    Require(Near(core::Apply(r.hand, point), point, 2e-3f), "and the hand's move is almost nothing");

    // A straight arm is at full stretch, so it is reported clamped, but it stays put.
    ArmIkInput straight = Base();
    straight.elbow = kStraightElbow;
    straight.wrist = kStraightWrist;
    straight.target_wrist = kStraightWrist;
    const ArmIkResult s = core::SolveArmIk(straight);
    Require(s.status == ArmIkStatus::Clamped, "a straight arm is at full reach");
    Require(Near(s.solved_wrist, kStraightWrist, 2e-3f), "and hardly moves");
}

void TestOutOfReach() {
    ArmIkInput in = Base();
    in.target_wrist = {-1.5f, 1.4f, -1.0f};
    ArmIkResult r = core::SolveArmIk(in);
    Require(r.status == ArmIkStatus::Clamped, "a far target is clamped");
    const float reach = Dist(kElbow, kShoulder) + Dist(kWrist, kElbow);
    Require(std::fabs(Dist(r.solved_wrist, kShoulder) - reach) < 1e-3f, "the arm is stretched out");
    Require(std::fabs(Dist(r.solved_elbow, kShoulder) - Dist(kElbow, kShoulder)) < 1e-4f,
        "its bones keep their length");
    const Vec3 toward = (in.target_wrist - kShoulder) * (1.0f / Dist(in.target_wrist, kShoulder));
    Require(Near(r.solved_wrist, kShoulder + toward * Dist(r.solved_wrist, kShoulder), 1e-4f),
        "and it points at the target");

    in.target_wrist = kShoulder;
    r = core::SolveArmIk(in);
    Require(r.status == ArmIkStatus::Clamped, "a target at the shoulder is clamped");
    Require(std::isfinite(r.solved_elbow.x) && std::isfinite(r.solved_wrist.y), "and the folded arm is a number");
    Require(std::fabs(Dist(r.solved_wrist, r.solved_elbow) - Dist(kWrist, kElbow)) < 1e-3f,
        "the forearm keeps its length folded");
}

// Marco's own arms are longer than the character's: a hand he holds out stands up to 0.92 m from the drawn shoulder.
// The arm goes there whole. A bone drawn longer never reached the picture.
void TestArmLeavesItsShoulder() {
    ArmIkInput in = Base();
    in.farthest = 1.9f;
    const float upper = Dist(kElbow, kShoulder), fore = Dist(kWrist, kElbow), whole = upper + fore;
    const Vec3 toward = Vec3{0.3f, 0.2f, -0.9f} * (1 / core::Length(Vec3{0.3f, 0.2f, -0.9f}));
    ArmIkResult before;
    for (float times = 0.70f; times < 1.895f; times += 0.005f) {
        in.target_wrist = kShoulder + toward * (whole * times);
        const ArmIkResult r = core::SolveArmIk(in);
        Require(r.status == ArmIkStatus::Ok && Near(r.solved_wrist, in.target_wrist), "the arm ends where the hand is");
        Require(std::fabs(Dist(r.solved_elbow, r.solved_shoulder) - upper) < 1e-4f && std::fabs(Dist(r.solved_wrist, r.solved_elbow) - fore) < 1e-4f,
            "both bones keep their length");
        const float gone = Dist(r.solved_shoulder, kShoulder) / whole;
        Require(times > 0.955f || gone < 1e-4f, "an arm that reaches keeps its shoulder");
        Require(gone < std::fmax(0.0f, times - 1) + 0.0101f, "and one that does not leaves it no farther than it needs");
        Require(Near(core::Apply(r.upper, kShoulder), r.solved_shoulder) && Near(core::Apply(r.upper, kElbow), r.solved_elbow) &&
                Near(core::Apply(r.forearm, kElbow), r.solved_elbow) && Near(core::Apply(r.forearm, kWrist), r.solved_wrist) &&
                Near(core::Apply(r.hand, kWrist), r.solved_wrist), "each move carries the joint it starts at");
        // The hand went 2.7 mm. An arm that only locked straight would throw the elbow in, by far more, just before it does.
        if (times > 0.701f) Require(Dist(r.solved_elbow, before.solved_elbow) < 2.1f * whole * 0.005f, "the elbow never snaps");
        before = r;
    }
    in.target_wrist = kShoulder + toward * (whole * 3);
    const ArmIkResult far = core::SolveArmIk(in);
    Require(far.status == ArmIkStatus::Clamped && std::fabs(Dist(far.solved_wrist, kShoulder) - whole * 1.9f) < 1e-3f,
        "a hand that cannot be there stops at the limit");
}

void TestCoincidentWristAndShoulder() {
    auto in = Base();
    in.wrist = in.target_wrist = in.shoulder;
    in.pole = in.elbow;
    const auto out = core::SolveArmIk(in);
    Require(out.status == ArmIkStatus::Clamped, "a coincident wrist at the shoulder has a valid clamped pose");
    Require(Dist(out.solved_wrist, in.shoulder) > 0, "the minimum reach also applies when the native wrist is at the shoulder");
    Require(Near(out.solved_elbow, in.elbow), "the folded elbow stays on its original side");
    Require(Near(core::Apply(out.forearm, in.wrist), out.solved_wrist), "the posed forearm actually reaches the solved wrist");
}

void TestPole() {
    // A pole on the line to the target gives no side to bend to: the elbow keeps the side it has, whichever that is.
    ArmIkInput in = Base();
    in.target_wrist = {0.35f, 1.25f, -0.30f};
    in.pole = kShoulder + (in.target_wrist - kShoulder) * 2.0f;
    const Vec3 axis = (in.target_wrist - kShoulder) * (1.0f / Dist(in.target_wrist, kShoulder));
    // The same arm turned half way round the line from the shoulder to the target: bent to the other side.
    const auto turned = [&](Vec3 point) {
        const Vec3 along = axis * Dot(point - kShoulder, axis);
        return kShoulder + along * 2.0f - (point - kShoulder);
    };
    const Vec3 arms[2][2] = {{kElbow, kWrist}, {turned(kElbow), turned(kWrist)}};
    for (const auto& arm : arms) {
        in.elbow = arm[0];
        in.wrist = arm[1];
        const ArmIkResult r = core::SolveArmIk(in);
        Require(r.status == ArmIkStatus::Ok && std::isfinite(r.solved_elbow.x), "a pole on the line still solves");
        const Vec3 before = (in.elbow - kShoulder) - axis * Dot(in.elbow - kShoulder, axis);
        const Vec3 after = (r.solved_elbow - kShoulder) - axis * Dot(r.solved_elbow - kShoulder, axis);
        Require(Dot(before, after) > 0.0f, "the elbow stays on the side it was on");
    }
}

void TestHandRotation() {
    ArmIkInput in = Base();
    in.target_wrist = {0.30f, 1.10f, -0.35f};
    in.drive_hand = true;
    in.target_hand = About({0, 1, 0}, 90.0f);  // the hand has none now: identity
    ArmIkResult r = core::SolveArmIk(in);
    const Vec3 offset{0.0f, 0.0f, -0.1f};
    // A quarter turn about +Y takes straight ahead (0, 0, -1) to the left (-1, 0, 0).
    Require(Near(core::Apply(r.hand, kWrist + offset), r.solved_wrist + Vec3{-0.1f, 0.0f, 0.0f}),
        "the hand takes the rotation asked");

    // The same rotation it already has changes nothing about how it points.
    in.current_hand = About({0, 1, 0}, 90.0f);
    r = core::SolveArmIk(in);
    Require(Near(core::Apply(r.hand, kWrist + offset), r.solved_wrist + offset),
        "a hand that already has it is not turned");

    // Turning from one rotation to another is the difference between them.
    in.target_hand = About({0, 1, 0}, 180.0f);
    r = core::SolveArmIk(in);
    Require(Near(core::Apply(r.hand, kWrist + offset), r.solved_wrist + Vec3{-0.1f, 0.0f, 0.0f}),
        "the hand turns by the difference");
}

void TestDegenerate() {
    ArmIkInput in = Base();
    in.elbow = in.shoulder;
    Require(core::SolveArmIk(in).status == ArmIkStatus::Degenerate, "a bone with no length is refused");
    in = Base();
    in.target_wrist.x = std::nanf("");
    const ArmIkResult r = core::SolveArmIk(in);
    Require(r.status == ArmIkStatus::Degenerate, "a target that is not a number is refused");
    const Vec3 p{0.1f, 0.2f, 0.3f};
    Require(Near(core::Apply(r.upper, p), p) && Near(core::Apply(r.forearm, p), p) && Near(core::Apply(r.hand, p), p),
            "a refusal moves nothing");
    Require(Near(r.solved_elbow, kElbow) && Near(r.solved_wrist, kWrist), "and leaves the joints where they are");
    in = Base();
    in.drive_hand = true;
    in.target_hand = {std::nanf(""), 0, 0, 1};
    Require(core::SolveArmIk(in).status == ArmIkStatus::Degenerate, "a rotation that is not a number is refused");
}

}  // namespace

int main() {
    TestReachableTarget();
    TestFixedPoint();
    TestOutOfReach();
    TestArmLeavesItsShoulder();
    TestCoincidentWristAndShoulder();
    TestPole();
    TestHandRotation();
    TestDegenerate();
    std::cout << "[PASS] The arm reaches what it can, grows only when it may, and bends toward the pole.\n";
}
