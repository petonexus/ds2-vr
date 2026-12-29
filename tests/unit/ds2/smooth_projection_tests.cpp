#include "ds2/smooth_projection.h"

#include <cstdio>

int main() {
    const XrPosef original{{0, 0, 0, 1}, {0, 0, 0}};
    const std::array<XrPosef, 2> poses{original, original};
    const XrFovf left{-.94f, .77f, .96f, -.96f}, right{-.77f, .94f, .96f, -.96f};
    const XrFovf drawn_left{-.958f, .788f, .978f, -.978f}, drawn_right{-.788f, .958f, .978f, -.978f};
    const std::array<XrFovf, 2> drawn{drawn_left, drawn_right};
    for (const float direction : {-1.f, 1.f}) {
        auto now = original;
        const auto yaw = ds2::TurnYaw(direction * 1.5f);
        now.orientation = {yaw.x, yaw.y, yaw.z, yaw.w};
        const std::array<XrView, 2> views{{{XR_TYPE_VIEW, nullptr, now, left}, {XR_TYPE_VIEW, nullptr, now, right}}};
        // At 90 Hz, a right stick at 60 degrees/s asks for 2.67 degrees on the fourth pulse.
        // The unadjusted and fully adjusted pictures both miss edges, but a shared partial correction fits.
        const auto turn = direction * (60.f * 4 / 90);
        const auto adjusted = ds2::SmoothProjection(poses, drawn, views, 0, turn, 44'444'444);
        if (!adjusted || (*adjusted)[0].y * direction <= yaw.y * direction ||
            (*adjusted)[0].y * direction >= ds2::TurnYaw(turn).y * direction ||
            (*adjusted)[0].y != (*adjusted)[1].y) {
            std::fputs("smooth projection: a common partial turn must cover both eyes\n", stderr);
            return 1;
        }
        if (ds2::SmoothProjection(poses, drawn, views, 0, 0, 44'444'444)) {
            std::fputs("smooth projection: head motion alone uses the drawn pose\n", stderr);
            return 1;
        }
    }
    return 0;
}
