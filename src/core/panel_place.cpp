#include "core/panel_place.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace core {
namespace {

// Where the head faces along the level, as a unit vector: its -Z with the height taken out. Rolling the head about -Z does
// not change it. Looking straight down or up that is too short to tell, so the top of the head goes instead: forward when
// the head is bent down, backward when it is bent back.
Vec3 Heading(const EyePair& eyes) {
    const auto head = HeadFromEyes(eyes).orientation;
    const auto ahead = Rotate(head, {0, 0, -1}), top = Rotate(head, {0, 1, 0});
    const float level = std::hypot(ahead.x, ahead.z);
    if (level > 0.2f) return {ahead.x / level, 0, ahead.z / level};
    const float sign = ahead.y < 0 ? 1.0f : -1.0f, along = std::hypot(top.x, top.z);
    return {sign * top.x / along, 0, sign * top.z / along};
}

}  // namespace

PanelPlane PanelBefore(const EyePair& eyes, float distance, float below_degrees, float width, float height) {
    const auto head = HeadFromEyes(eyes).position;
    const auto forward = Heading(eyes);
    const float below = below_degrees * std::numbers::pi_v<float> / 180;
    const auto position = head + forward * (distance * std::cos(below)) + Vec3{0, -distance * std::sin(below), 0};
    const auto back = head - position, z = back * (1 / Length(back));
    const auto side = Cross(Vec3{0, 1, 0}, z), x = side * (1 / Length(side));  // level, so the panel is upright
    return {{FromAxes(x, Cross(z, x), z), position}, width, height};
}

std::optional<PanelPlane> LabelAbovePreview(const Pose& head, Vec3 target, float aspect) {
    const auto forward = target - head.position;
    const auto distance = Length(forward);
    constexpr float max_view_angle_cos = .60f;
    if (!(distance >= .35f && distance <= 20.f && aspect > 0 && std::isfinite(aspect) &&
          Dot(forward, Rotate(head.orientation, {0, 0, -1})) >= max_view_angle_cos * distance)) return {};

    const auto position = target + Vec3{0, std::clamp(distance * .07f, .15f, .60f), 0};
    const auto back = head.position - position;
    const auto side = Cross(Vec3{0, 1, 0}, back);
    const float level = Length(side);
    if (!(level >= .05f)) return {};
    const auto z = back * (1 / Length(back)), x = side * (1 / level);
    const float width = distance * .18f;
    return PanelPlane{{FromAxes(x, Cross(z, x), z), position}, width, width / aspect};
}

PanelPlane CountBelow(const Pose& head) {
    constexpr float away = 1.2f, below = 14 * std::numbers::pi_v<float> / 180, size = .13f;
    const Quat up{std::sin(-below / 2), 0, 0, std::cos(-below / 2)};  // it leans back to face the eyes
    return {{Multiply(head.orientation, up), head.position + Rotate(head.orientation, {0, -away * std::sin(below), -away * std::cos(below)})}, size, size};
}

std::optional<PanelPoint> PointOn(const PanelPlane& plane, const Pose& aim, std::uint32_t columns, std::uint32_t rows) {
    if (!(plane.width > 0 && plane.height > 0)) return std::nullopt;
    const auto& turn = plane.pose.orientation;
    const auto front = Rotate(turn, {0, 0, 1}), ray = Rotate(aim.orientation, {0, 0, -1});
    const float in_front = Dot(aim.position - plane.pose.position, front);  // above 0 on the side that is shown
    const float closing = -Dot(ray, front);                                 // above 0 when the ray goes toward it
    // Each test is written so that a number that is not one fails it.
    if (!(in_front > 0 && closing > 0)) return std::nullopt;
    const float along = in_front / closing;
    if (!(along <= kPanelReach)) return std::nullopt;
    const auto offset = aim.position + ray * along - plane.pose.position;
    const float across = Dot(offset, Rotate(turn, {1, 0, 0})), up = Dot(offset, Rotate(turn, {0, 1, 0}));
    if (!(std::abs(across) <= plane.width / 2 && std::abs(up) <= plane.height / 2)) return std::nullopt;
    return PanelPoint{(across / plane.width + 0.5f) * static_cast<float>(columns), (0.5f - up / plane.height) * static_cast<float>(rows), along};
}

Vec3 PlaceOn(const PanelPlane& plane, float x, float y, std::uint32_t columns, std::uint32_t rows) {
    const float across = (x / static_cast<float>(columns) - 0.5f) * plane.width, up = (0.5f - y / static_cast<float>(rows)) * plane.height;
    return plane.pose.position + Rotate(plane.pose.orientation, {1, 0, 0}) * across + Rotate(plane.pose.orientation, {0, 1, 0}) * up;
}

}  // namespace core
