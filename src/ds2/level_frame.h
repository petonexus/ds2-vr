// The body of a rider in level axes. The board leans into a bend by 40 degrees and more, and the player's model with it, while his eyes
// stay level. What stands him up under them measures heights along the model's own axis, so it is given the pose as it is in the
// level world, and its answer goes back into the model.
#pragma once

#include "ds2/body_lift.h"

namespace ds2 {

class LevelFrame {
public:
    // `up` is the level world's in the model, of length one.
    explicit LevelFrame(core::Vec3 up) noexcept : to_(core::RotationBetween(up, {0, 0, 1})), back_(core::Conjugate(to_)) {}

    ArmAnchor Into(const ArmAnchor& at) const noexcept { return {Into(at.eyes), Into(at.right), Into(at.up), Into(at.back), at.shoulders_lower}; }
    // The trunk, the arms and the legs. The fingers stay as they are, which nothing there reads.
    decima::ArmPoseSample Into(decima::ArmPoseSample pose) const noexcept {
        for (auto& joint : pose.joints) joint.model = Into(joint.model);
        for (auto& socket : pose.sockets) if (socket) socket = Into(*socket);
        if (pose.spine) for (auto& joint : *pose.spine) joint = Into(joint);
        if (pose.legs) {
            pose.legs->hips = Into(pose.legs->hips);
            for (auto& leg : pose.legs->joints) for (auto& joint : leg) joint = Into(joint);
            for (auto& toe : pose.legs->toes) if (toe) toe = Into(*toe);
        }
        return pose;
    }
    BodyLift Back(BodyLift lift) const noexcept {
        for (auto& joint : lift.spine) joint = Back(joint);
        lift.lower.hips = Back(lift.lower.hips);
        for (auto& leg : lift.lower.legs) for (auto& joint : leg) joint = Back(joint);
        return lift;
    }
    Torso Back(Torso torso) const noexcept {
        for (auto& joint : torso.spine) joint = Back(joint);
        torso.shoulders = Back(torso.shoulders);
        if (torso.clavicles) torso.clavicles = Back(*torso.clavicles);
        if (torso.board_grip_center) torso.board_grip_center = Back(*torso.board_grip_center);
        for (auto* axis : {&torso.right, &torso.forward, &torso.up}) *axis = Back(*axis);
        return torso;
    }

private:
    core::Vec3 Into(core::Vec3 v) const noexcept { return core::Rotate(to_, v); }
    core::Vec3 Back(core::Vec3 v) const noexcept { return core::Rotate(back_, v); }
    core::RigidMove Back(const core::RigidMove& move) const noexcept {
        return {core::Multiply(back_, core::Multiply(move.rotation, to_)), Back(move.pivot), Back(move.move)};
    }

    core::Quat to_, back_;
};

}  // namespace ds2
