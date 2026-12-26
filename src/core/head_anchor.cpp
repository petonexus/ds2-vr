#include "core/head_anchor.h"

namespace core {

Pose TrackingToWorld(const Pose& world_from_neutral_head, const Pose& tracking_from_neutral_head) {
    const Quat inverse = Conjugate(tracking_from_neutral_head.orientation);
    const Pose neutral_head_from_tracking{inverse, Rotate(inverse, tracking_from_neutral_head.position * -1.0f)};
    return TransformPose(world_from_neutral_head, neutral_head_from_tracking);
}

Pose TransformPose(const Pose& transform, const Pose& pose) {
    return {Multiply(transform.orientation, pose.orientation),
            transform.position + Rotate(transform.orientation, pose.position)};
}

EyePair TransformEyes(const Pose& transform, const EyePair& eyes) {
    return {TransformPose(transform, eyes.left), TransformPose(transform, eyes.right)};
}

}  // namespace core
