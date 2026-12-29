#include "room.h"

namespace lab {

std::vector<Box> Room() {
    std::vector<Box> boxes;
    for (int x = -4; x <= 4; ++x) {
        for (int z = -8; z <= 1; ++z) {
            const float shade = (x + z) % 2 == 0 ? 0.10f : 0.22f;
            boxes.push_back({{{}, {static_cast<float>(x), -0.05f, static_cast<float>(z)}}, {1, 0.1f, 1}, shade, shade, shade});
        }
    }
    for (int metre = 1; metre <= 8; ++metre) {
        boxes.push_back({{{}, {-2, 0.9f, -static_cast<float>(metre)}}, {0.08f, 1.8f, 0.08f}, 0.15f, 0.35f, 0.8f});
    }
    boxes.push_back({{{}, {0.5f, 0.25f, -2}}, {0.5f, 0.5f, 0.5f}, 0.8f, 0.45f, 0.1f});
    boxes.push_back({{{}, {0.5f, 0.65f, -2}}, {0.4f, 0.3f, 0.4f}, 0.85f, 0.75f, 0.2f});
    boxes.push_back({{{}, {1.8f, 1, -4.5f}}, {1, 2, 1}, 0.2f, 0.6f, 0.3f});
    return boxes;
}

void AddAim(const core::Pose& aim, bool pulled, std::vector<Box>& boxes) {
    const core::Vec3 middle = aim.position + core::Rotate(aim.orientation, {0, 0, -0.5f});
    boxes.push_back({{aim.orientation, middle}, {0.006f, 0.006f, 1}, pulled ? 0.1f : 0.9f, pulled ? 0.9f : 0.2f, 0.1f});
}

void AddHands(const xr::ControllerFrame& controllers, std::vector<Box>& boxes) {
    for (const xr::Hand hand : xr::kHands) {
        const xr::ControllerPoses& pose = controllers.pose[hand];
        if (pose.grip.valid) boxes.push_back({pose.grip.pose, {0.05f, 0.04f, 0.1f}, 0.9f, 0.9f, 0.9f});
        if (pose.aim.valid) AddAim(pose.aim.pose, controllers.input[hand].trigger > 0.5f, boxes);
    }
}

}  // namespace lab
