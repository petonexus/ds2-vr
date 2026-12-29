// The light on an edge lies on the edge, along it, and faces the player.
#include "core/edge_light.h"

#include <cstdio>

namespace {

int failures = 0;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "edge light: %s\n", why);
    ++failures;
}

}  // namespace

int main() {
    using core::Vec3;
    const core::Pose head{{}, {.1f, 1.7f, .2f}};
    for (const Vec3 along : {Vec3{1, 0, 0}, Vec3{-1, 0, 0}, Vec3{.8f, 0, -.6f}, Vec3{.8f, .6f, 0}}) {
        for (const Vec3 at : {Vec3{0, 2.1f, -.7f}, Vec3{.3f, 1.2f, -.5f}, Vec3{-.4f, 1.7f, -.9f}}) {
            const auto plane = core::LightEdge(head, at, along);
            Check(plane.has_value(), "an edge before the player is lit");
            if (!plane) continue;
            Check(core::Length(plane->pose.position - at) < .0001f, "at its own place, so each eye sees it at its depth");
            const auto x = core::Rotate(plane->pose.orientation, {1, 0, 0}), z = core::Rotate(plane->pose.orientation, {0, 0, 1});
            Check(std::abs(std::abs(core::Dot(x, along)) - 1) < .0001f && x.x > 0, "along the edge, from the player's left to the right");
            Check(core::Dot(z, head.position - at) > .3f * core::Length(head.position - at), "with its front to the player");
        }
    }
    Check(!core::LightEdge(head, {.1f, 1.7f, -.8f}, {0, 0, 1}), "none on an edge that runs straight away from the eyes");
    Check(!core::LightEdge(head, {.1f, 1.7f, .15f}, {1, 0, 0}) && !core::LightEdge(head, {0, 1.7f, -9}, {1, 0, 0}) &&
          !core::LightEdge(head, {0, 1.7f, -.7f}, {}), "nor in the face, far away, or without a direction");

    // Both hands: one strip along the edge, with a light in it before each.
    const Vec3 edge{0, 1.4f, -.6f};
    for (const float apart : {.05f, .40f, 1.1f}) {
        for (const float crossed : {1.f, -1.f}) {
            const Vec3 left = edge - Vec3{crossed * apart / 2, 0, 0}, right = edge + Vec3{crossed * apart / 2, 0, 0};
            const auto strip = core::LightEdge(head, core::EdgeGlows{core::EdgeGlow{left, {1, 0, 0}, .4f}, core::EdgeGlow{right, {1, 0, 0}, .9f}});
            Check(strip && core::Length(strip->plane.pose.position - edge) < .001f, "it stands between them");
            if (!strip) continue;
            Check(std::abs(strip->plane.width - core::kEdgeLightWidth - apart) < .001f && std::abs(strip->apart - apart) <= .016f, "as wide as both need");
            Check((strip->left < strip->right) == (crossed > 0), "each light is on the side of its own hand");
        }
    }
    const auto one = core::LightEdge(head, core::EdgeGlows{std::nullopt, core::EdgeGlow{edge, {1, 0, 0}, .5f}});
    Check(one && one->left == .5f && !one->right && !one->apart && one->plane.width == core::kEdgeLightWidth, "one hand has the picture of one");
    Check(!core::LightEdge(head, core::EdgeGlows{}), "and no hand has none");

    core::EdgeFade fade;
    std::uint64_t now = 1000;
    const auto run = [&](int ms, const std::optional<core::EdgeGlow>& could) { for (int i = 0; i < ms; i += 10) fade.Step(now += 10, could); };
    run(60, core::EdgeGlow{edge, {1, 0, 0}, 1});
    Check(fade.seen() && fade.seen()->light > .3f && fade.seen()->light < .7f, "it comes up softly");
    run(200, core::EdgeGlow{edge, {1, 0, 0}, 1});
    Check(fade.seen() && fade.seen()->light == 1, "all the way");
    run(100, {});
    Check(fade.seen() && fade.seen()->light > .5f && core::Length(fade.seen()->at - edge) < .001f, "a tenth of a second without it is hardly seen");
    run(400, {});
    Check(!fade.seen(), "then it is gone");
    return failures ? 1 : 0;
}
