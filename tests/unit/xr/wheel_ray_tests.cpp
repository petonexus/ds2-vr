// The line from the right hand to the item of the wheel that it points at.
#include "xr/wheel_ray.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "xr/gear_wheel.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "wheel ray: %s\n", why);
    std::exit(1);
}
bool Near(core::Vec3 a, core::Vec3 b) { return core::Length(a - b) < .001f; }

}  // namespace

int main() {
    const core::Vec3 head{0, 1.6f, 0};
    const core::Quat back{std::sin(.15f), 0, 0, std::cos(.15f)};  // the wheel leans towards the eyes
    const core::PanelPlane wheel{{back, {-.1f, 1.3f, -.9f}}, .45f, .45f};
    for (const auto hand : {core::Vec3{.25f, 1.05f, -.35f}, core::Vec3{.05f, 1.35f, -.3f}, core::Vec3{.5f, 1.5f, -.4f}}) {
        for (const auto point : {std::array{0.f, 0.f}, std::array{.6f, -.5f}, std::array{-.7f, .4f}}) {
            const auto line = xr::LayWheelRay(wheel, hand, point, head);
            Check(!!line, "a hand that points at the wheel has a line");
            const auto axis = [&](core::Vec3 v) { return core::Rotate(line->pose.orientation, v); };
            const auto top = line->pose.position + axis({0, line->height / 2, 0}), low = line->pose.position - axis({0, line->height / 2, 0});
            Check(Near(top, wheel.pose.position + core::Rotate(back, {point[0] * .225f, -point[1] * .225f, 0})), "it ends on the very point");
            Check(std::abs(core::Length(low - hand) - .06f) < .001f && core::Length(low - top) < core::Length(hand - top), "and begins just before the hand");
            Check(std::abs(core::Dot(axis({1, 0, 0}), head - line->pose.position)) < .001f && core::Dot(axis({0, 0, 1}), head - line->pose.position) > 0,
                  "with its front to the eyes, so it is as wide from every side");
            Check(line->width <= .006f, "thin");
            // The point is what the wheel itself makes of the ray.
            const auto forward = (top - hand) * (1 / core::Length(top - hand)), right = core::Cross(forward, core::Vec3{0, 1, 0});
            const auto x = right * (1 / core::Length(right));
            xr::ControllerFrame frame;
            frame.pose.right.aim = {true, true, {core::FromAxes(x, core::Cross(forward * -1, x), forward * -1), hand}};
            const auto hit = xr::RayOnWheel(wheel.pose, frame, wheel.width);
            Check(hit && std::abs((*hit)[0] - point[0]) < .01f && std::abs((*hit)[1] - point[1]) < .01f, "where the wheel shows its pointer");
        }
    }
    Check(!xr::LayWheelRay(wheel, wheel.pose.position + core::Vec3{0, 0, .08f}, {0, 0}, head), "a hand at the wheel needs none");
    const auto away = wheel.pose.position - head;
    Check(!xr::LayWheelRay(wheel, head + away * .3f, {0, 0}, head), "nor eyes that look along it");
    std::puts("wheel ray: ok");
}
