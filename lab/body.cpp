#include "body.h"

#include <cmath>

#include "core/head_anchor.h"
#include "room.h"
#include "xr/convert.h"

namespace lab {
namespace {

Box Bone(core::Vec3 start, core::Vec3 end, float width, core::Vec3 colour) {
    const core::Vec3 delta = end - start;
    const float length = core::Length(delta);
    const core::Vec3 direction = delta * (1.0f / length);
    // Shortest turn from +Y to the direction of the bone. Choose X for the half turn when it points straight down.
    const float cos_half = std::sqrt((1.0f + direction.y) * 0.5f);
    const core::Quat q = cos_half > 0.001f
        ? core::Quat{direction.z / (2.0f * cos_half), 0, -direction.x / (2.0f * cos_half), cos_half}
        : core::Quat{1, 0, 0, 0};
    return {{q, start + delta * 0.5f}, {width, length, width}, colour.x, colour.y, colour.z};
}

}  // namespace

core::EyePair BodyView::Frame(const xr::StereoFrame& frame, const xr::ControllerFrame& controllers, std::vector<Box>& boxes) {
    const core::EyePair tracking_eyes = xr::ToEyes(frame.views);
    core::BodyInput input;
    input.focused = controllers.focused;
    input.move_active = controllers.input.left.active;
    input.move_x = controllers.input.left.stick_x;
    input.move_y = controllers.input.left.stick_y;
    input.turn_active = controllers.input.right.active;
    input.turn_x = controllers.input.right.stick_x;
    if (controllers.pose.left.grip.tracked) input.grips[0] = controllers.pose.left.grip.pose;
    if (controllers.pose.right.grip.tracked) input.grips[1] = controllers.pose.right.grip.pose;

    pose_ = body_.Update(static_cast<double>(frame.display_time) * 1e-9, core::HeadFromEyes(tracking_eyes), input);
    boxes.push_back({pose_.torso, {0.34f, 0.42f, 0.18f}, 0.26f, 0.32f, 0.40f});
    for (std::size_t index = 0; index < pose_.arms.size(); ++index) {
        const auto& arm = pose_.arms[index];
        if (!arm) continue;
        const core::Vec3 colour = index == 0 ? core::Vec3{0.04f, 0.79f, 0.95f} : core::Vec3{0.95f, 0.08f, 0.68f};
        boxes.push_back(Bone(arm->shoulder, arm->elbow, 0.075f, colour));
        boxes.push_back(Bone(arm->elbow, arm->hand.position, 0.060f, colour));
        boxes.push_back({arm->hand, {0.075f, 0.055f, 0.11f}, colour.x, colour.y, colour.z});

        const xr::Hand hand = xr::kHands[index];
        const xr::HandPose& aim = controllers.pose[hand].aim;
        if (aim.tracked) {
            core::Pose world_aim = core::TransformPose(pose_.world_from_tracking, aim.pose);
            world_aim.position = arm->hand.position;
            AddAim(world_aim, controllers.input[hand].trigger > 0.5f, boxes);
        }
    }
    return core::TransformEyes(pose_.world_from_tracking, tracking_eyes);
}

}  // namespace lab
