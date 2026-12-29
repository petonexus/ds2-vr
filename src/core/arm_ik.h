// Two-bone arm IK: where to move an arm so the wrist reaches a target, with both bones keeping their length. The shoulder
// stays, or comes along where the caller allows it and the arm is too short. The result is rigid moves for the parts of the
// body, not a skeleton, so it fits whatever draws the arm.
#pragma once

#include "core/pose.h"

namespace core {

// Rotate by `rotation` about `pivot`, then translate by `move`. Apply it to the points of one part of the body.
struct RigidMove {
    Quat rotation;
    Vec3 pivot;
    Vec3 move;
};

Vec3 Apply(const RigidMove& move, Vec3 point);

// The shortest turn that takes the direction `from` onto the direction `to`.
Quat RotationBetween(Vec3 from, Vec3 to);

struct ArmIkInput {
    // Where the joints are now, in the world.
    Vec3 shoulder;
    Vec3 elbow;
    Vec3 wrist;
    Vec3 target_wrist;  // where the wrist should be
    Vec3 pole;          // a point in the world the elbow bends toward
    // The hand follows the forearm, unless this is set: then it takes `target_hand` from the rotation it has now.
    bool drive_hand = false;
    Quat target_hand;
    Quat current_hand;
    // How many of its own lengths from the shoulder the arm goes after a target that it cannot reach. Past its own length the
    // whole arm leaves the shoulder towards the target. 1 keeps the shoulder.
    float farthest = 1;
};

enum class ArmIkStatus {
    Ok,
    Clamped,     // the target is out of reach, or too close to the shoulder: the arm points straight at it or is folded
    Degenerate,  // a bone has no length, or an input is not a number: no move at all
};

struct ArmIkResult {
    ArmIkStatus status = ArmIkStatus::Degenerate;
    // Each move takes the points of its own part from where they are now to where they belong; none builds on another.
    RigidMove upper;    // the upper arm
    RigidMove forearm;  // the forearm
    RigidMove hand;     // the wrist, the hand and every finger
    Vec3 solved_shoulder;
    Vec3 solved_elbow;
    Vec3 solved_wrist;
};

// The elbow lies in the plane of the shoulder, the target and the pole. A pole on the line from the shoulder to the
// target leaves the elbow bending the way it does now.
ArmIkResult SolveArmIk(const ArmIkInput& input);

}  // namespace core
