#include "ds2/scene_eyes.h"

#include <algorithm>
#include <cmath>

namespace ds2 {
namespace {

double Apart(const std::array<double, 3>& a, const std::array<double, 3>& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

}  // namespace

decima::ViewFrustum EyesOfBody(const decima::SceneBody::Trunk& trunk, const decima::ViewFrustum& camera) {
    const auto axis = [](core::Vec3 way) { return std::array{way.x, way.y, way.z}; };
    auto eyes = camera;
    eyes.axis_right = axis(trunk.right), eyes.axis_forward = axis(trunk.ahead), eyes.axis_up = axis(trunk.up);
    for (std::size_t i = 0; i < 3; ++i) eyes.position[i] = trunk.head[i] + SceneEyes::kOver * eyes.axis_up[i] + SceneEyes::kBefore * eyes.axis_forward[i];
    return eyes;
}

std::optional<SceneStand::Seen> SceneEyes::Follow(const decima::ViewFrustum& camera, const std::optional<decima::SceneBody>& body, bool cut, std::uint64_t now) {
    if (!body || !body->bound || body->hidden || !body->trunk) return Reset(), std::nullopt;
    if (body->held && cut) return Reset(), std::nullopt;  // across a cut he may be anywhere
    const auto eyes = EyesOfBody(*body->trunk, camera);
    if (!(Apart(eyes.position, camera.position) < (at_ ? kGoes : kComes))) return Reset(), std::nullopt;
    const bool first = !at_, jumped = !first && Apart(eyes.position, last_) > kJump;
    if (first) {
        // A scene that has just begun has no picture yet that this one would break into.
        if (!since_) since_ = now;
        if (!cut && now - *since_ < kSureMs) return {};
    }
    if (first || jumped) {
        at_ = Level(eyes);
        stood_ = now;
    } else {
        const auto part = [&](std::uint64_t slow) { return -std::expm1(-static_cast<double>(now - seen_) / static_cast<double>(slow)); };
        for (std::size_t i = 0; i < 3; ++i) at_->position[i] += part(i == 2 ? kUpMs : kAlongMs) * (eyes.position[i] - at_->position[i]);
        at_->near_plane = camera.near_plane;
        at_->far_plane = camera.far_plane;
    }
    last_ = eyes.position;
    seen_ = now;
    return SceneStand::Seen{.way = SceneWay::Eyes, .view = *at_, .light = std::min(1.f, static_cast<float>(now - stood_) / static_cast<float>(SceneStand::kInMs)),
                            .moved = first || jumped || cut};
}

}  // namespace ds2
