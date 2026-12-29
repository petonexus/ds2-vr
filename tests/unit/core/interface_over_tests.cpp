// The game's markings over the view of a headset with another lens than the game's.
#include "core/interface_over.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "interface over: %s\n", what);
    std::exit(1);
}

core::Quat About(core::Vec3 axis, float degrees) {
    const float half = degrees * std::numbers::pi_v<float> / 360, s = std::sin(half);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
}

}  // namespace

int main() {
    // The game's camera while both eyes are drawn, run S072, trial 001: right .1988748 and top .0832499 at near .2.
    constexpr float across = .1988748f / .2f, up = .0832499f / .2f;
    for (const float heading : {0.f, 70.f, -160.f}) {
        for (const float pitch : {0.f, 25.f, -40.f, 75.f}) {
            const auto look = core::Multiply(About({0, 1, 0}, heading), About({1, 0, 0}, pitch));  // where the game's camera looks
            for (const float roll : {0.f, 12.f, -30.f}) {
                const core::Pose head{core::Multiply(look, About({0, 0, 1}, roll)), {.2f, 1.6f, -.1f}};
                const auto plane = core::InterfaceOver(head, {}, across, up / across, 2);
                for (const float x : {-.9f, -.3f, 0.f, .5f, .95f}) {
                    for (const float y : {-.8f, 0.f, .6f}) {
                        // A thing that the game's camera sees at (x, y) of its picture, from -1 to 1.
                        const auto thing = core::Rotate(look, {x * across, y * up, -1});
                        const auto mark = plane.pose.position - head.position +
                                          core::Rotate(plane.pose.orientation, {x * plane.width / 2, y * plane.height / 2, 0});
                        Check(core::Dot(thing, mark) / (core::Length(thing) * core::Length(mark)) > .99999f,
                              "a marking lies on what it marks, with the head turned, raised or tilted");
                    }
                }
            }
        }
    }
    const auto down = core::InterfaceOver({About({1, 0, 0}, -90), {}}, {}, across, up / across, 2);
    Check(std::isfinite(down.pose.orientation.w) && std::fabs(down.pose.position.y + 2) < 1e-3f, "straight down it is still a place");
}
