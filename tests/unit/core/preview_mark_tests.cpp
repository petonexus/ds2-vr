// The mark on the spot where a tool would build, seen by both eyes.
#include "core/preview_mark.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "preview mark: %s\n", what);
    std::exit(1);
}

core::Quat About(core::Vec3 axis, float degrees) {
    const float half = degrees * std::numbers::pi_v<float> / 360, s = std::sin(half);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
}

// The point of the picture at `u` from the left and `v` from the lower edge, of 1.
core::Vec3 At(const core::PanelPlane& plane, float u, float v) {
    return plane.pose.position + core::Rotate(plane.pose.orientation, {(u - .5f) * plane.width, (v - .5f) * plane.height, 0});
}

}  // namespace

int main() {
    const core::Pose tilted{core::Multiply(About({1, 0, 0}, -27), About({0, 0, 1}, 39)), {.2f, 1.4f, .15f}};
    const auto dot = core::LadderAimDot(tilted);
    Check(dot.width == dot.height && core::Length(At(dot, .5f, .5f) - tilted.position - core::Rotate(tilted.orientation, {0, 0, -2})) < .0001f,
          "the dot is centered between the eyes even with a tilted head");
    // Standing and crouched. The first spot is the anchor's in run S076, trial 024, from the player's feet.
    for (const float eyes : {1.65f, .95f}) {
        for (const core::Vec3 spot : {core::Vec3{.01f, .41f, -1.59f}, {0, 0, -4}, {-3, 1.2f, -2}, {6, -2, 9}, {.3f, 0, -.4f}, {0, 6, -8}, {0, 0, -19}}) {
            std::optional<core::PanelPlane> level;
            for (const auto& turn : {core::Quat{}, About({0, 1, 0}, 75), About({0, 0, 1}, 35), About({1, 0, 0}, -50)}) {
                const core::Pose head{turn, {0, eyes, 0}};
                const auto mark = core::MarkPreview(head, spot);
                Check(mark.has_value(), "a mark for every place in reach");
                if (!level) level = mark;
                Check(core::Length(mark->pose.position - level->pose.position) < 1e-5f, "a head that turns or tilts does not move it");
                Check(core::Length(At(*mark, .5f, core::kMarkFoot) - spot) < 1e-3f, "its foot is on the spot itself");

                // So each eye finds the foot where the spot is, at the spot's own depth and not at that of a flat picture.
                for (const float side : {-.0315f, .0315f}) {
                    const auto eye = head.position + core::Rotate(turn, {side, 0, 0});
                    const auto a = At(*mark, .5f, core::kMarkFoot) - eye, b = spot - eye;
                    Check(core::Dot(a, b) / (core::Length(a) * core::Length(b)) > .99999f, "each eye sees it there");
                }
                const auto to_head = head.position - mark->pose.position;
                const auto front = core::Rotate(mark->pose.orientation, {0, 0, 1}), up = core::Rotate(mark->pose.orientation, {0, 1, 0});
                Check(core::Dot(front, to_head) > .5f * core::Length(to_head), "its front is to the eyes, never its edge");
                Check(std::fabs(core::Rotate(mark->pose.orientation, {1, 0, 0}).y) < 1e-5f && up.y > .6f, "it stands up, whatever the head's roll");
                const auto tall = At(*mark, .5f, 1) - At(*mark, .5f, 0);
                const auto sight = to_head * (1 / core::Length(to_head));
                const float seen = core::Length(tall - sight * core::Dot(tall, sight)) / core::Length(to_head);
                Check(seen > .12f, "and at least 7 degrees tall from anywhere");
                Check(mark->height >= 1 && mark->height <= 4.01f && mark->width == mark->height * core::kMarkAspect, "the size of a post");
            }
        }
    }
    const core::Pose head{{}, {0, 1.65f, 0}};
    const float nan = std::numeric_limits<float>::quiet_NaN();
    Check(!core::MarkPreview(head, {0, 1.65f, -.2f}) && !core::MarkPreview(head, {0, 0, -30}) && !core::MarkPreview(head, {0, 0, 0}) &&
              !core::MarkPreview(head, {nan, 0, -2}) && !core::MarkPreview({{}, {0, nan, 0}}, {0, 0, -2}),
          "nothing at the eyes, out of reach, straight below or at no place at all");
}
