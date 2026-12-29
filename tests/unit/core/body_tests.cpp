#include "core/body.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Require(bool condition, const char* what) {
    if (condition) return;
    std::fprintf(stderr, "%s\n", what);
    std::exit(1);
}

bool Near(core::Vec3 actual, core::Vec3 expected, float tolerance = 0.001f) {
    return core::Length(actual - expected) < tolerance;
}

core::Vec3 Place(const core::Pose& transform, core::Vec3 tracking) {
    return transform.position + core::Rotate(transform.orientation, tracking);
}

void MoveOnTheFloor() {
    const core::Pose head{{0, 0.7071068f, 0, 0.7071068f}, {0, 1.7f, 0}};
    core::Body body;
    core::BodyInput input;
    input.focused = true;
    input.move_active = true;
    input.move_y = 0.1f;
    body.Update(0, head, input);
    Require(Near(body.Update(0.1, head, input).world_from_tracking.position, {}), "left stick has a dead zone");

    input.move_y = 1.0f;
    const core::Vec3 walked = body.Update(0.2, head, input).world_from_tracking.position;
    Require(walked.x < -0.10f && Near(walked, {walked.x, 0, 0}), "left stick walks on the floor in the direction of the head");
    input.move_x = 1.0f;
    const core::Vec3 diagonal = body.Update(0.3, head, input).world_from_tracking.position - walked;
    Require(std::abs(core::Length(diagonal) - core::Length(walked)) < 0.001f, "diagonal input has the same top speed");
    Require(Near(body.Update(1.0, head, input).world_from_tracking.position, walked + diagonal),
            "a long frame gap does not jump across the room");
    input.move_active = false;
    Require(Near(body.Update(1.1, head, input).world_from_tracking.position, walked + diagonal),
            "an inactive left controller cannot move the body");
}

void TurnAroundTheHead() {
    constexpr float s = 0.7071068f;
    const core::Pose head{{}, {0.4f, 1.7f, -0.2f}};
    const core::Vec3 forward{0, 0, -1};
    core::Body body;
    core::BodyInput input;
    input.focused = input.turn_active = true;
    body.Update(0, head, input);
    input.turn_x = 1;
    const core::Pose turned = body.Update(0.01, head, input).world_from_tracking;
    Require(Near(Place(turned, head.position), head.position), "a snap keeps the offset head at its world position");
    Require(Near(core::Rotate(turned.orientation, forward), {s, 0, -s}), "right stick turns right by 45 degrees");
    const core::Pose held = body.Update(0.02, head, input).world_from_tracking;
    Require(Near(core::Rotate(held.orientation, forward), {s, 0, -s}), "the held stick does not repeat");

    input.focused = false;
    body.Update(0.03, head, input);
    input.focused = true;
    input.turn_x = -1;
    const core::Pose regained = body.Update(0.04, head, input).world_from_tracking;
    Require(Near(core::Rotate(regained.orientation, forward), {s, 0, -s}), "a held stick cannot turn on focus regain");
    input.turn_x = 0;
    body.Update(0.05, head, input);
    input.turn_x = -1;
    const core::Pose back = body.Update(0.06, head, input).world_from_tracking;
    Require(Near(core::Rotate(back.orientation, forward), forward) && Near(back.position, {}),
            "centering allows the next turn and backs out the previous one");
}

void ArmsFollowIndependentGrips() {
    const core::Pose head{{}, {0, 1.7f, 0}};
    const core::Pose left{{}, {-0.26f, 1.24f, -0.30f}};
    const core::Pose right{{0, 0, 0.7071068f, 0.7071068f}, {0.30f, 1.23f, -0.29f}};
    core::Body body;
    core::BodyInput input;
    input.focused = true;
    input.grips = {left, right};

    const core::BodyPose first = body.Update(0.0, head, input);
    Require(first.arms[0] && first.arms[1], "both tracked controllers drive arms");
    const core::BodyArm& start = *first.arms[0];
    Require(Near(start.hand.position, left.position) && Near(first.arms[1]->hand.position, right.position),
            "reachable wrists land at their own grip poses");
    Require(Near(core::Rotate(first.arms[1]->hand.orientation, {1, 0, 0}), {0, 1, 0}),
            "the right wrist keeps grip orientation");
    Require(start.shoulder.x < 0 && first.arms[1]->shoulder.x > 0, "shoulders stay on their respective sides");

    input.grips[0]->position.x -= 0.08f;
    const core::BodyPose next = body.Update(0.01, head, input);
    Require(next.arms[0] && next.arms[1], "both arms stay visible");
    const core::BodyArm& moving = *next.arms[0];
    Require(moving.hand.position.x < left.position.x && moving.hand.position.x > input.grips[0]->position.x + 0.001f,
            "a fresh left sample is smoothed toward the new grip");
    Require(Near(start.shoulder, moving.shoulder) && Near(next.arms[1]->hand.position, right.position),
            "a left change leaves both shoulders and the right wrist in place");
    Require(std::abs(core::Length(moving.elbow - moving.shoulder) - core::Length(start.elbow - start.shoulder)) < 0.001f &&
                std::abs(core::Length(moving.hand.position - moving.elbow) - core::Length(start.hand.position - start.elbow)) < 0.001f,
            "IK preserves both arm lengths");

    input.grips[0].reset();
    const core::BodyPose lost = body.Update(0.02, head, input);
    Require(!lost.arms[0] && lost.arms[1], "losing one grip hides only that arm");
    input.grips[0] = core::Pose{{}, {-0.26f, 1.33f, -0.16f}};
    const core::BodyPose found = body.Update(0.03, head, input);
    Require(found.arms[0] && Near(found.arms[0]->hand.position, input.grips[0]->position),
            "reacquiring the grip resets its filter to the new sample");

    input.grips[0]->position.z = -2.0f;
    const core::BodyPose stretched = body.Update(0.24, head, input);
    Require(stretched.arms[0] && core::Length(stretched.arms[0]->hand.position - stretched.arms[0]->shoulder) < 0.6f,
            "unreachable grips do not stretch the arm");
}

}  // namespace

int main() {
    MoveOnTheFloor();
    TurnAroundTheHead();
    ArmsFollowIndependentGrips();
}
