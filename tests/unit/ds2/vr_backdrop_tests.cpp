// Where the soft edge stands: past the edge of the submitted picture the same directions go on, whatever the head and the stick do.
#include "ds2/vr_backdrop.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "ds2/smooth_projection.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "backdrop: %s\n", why);
    std::exit(1);
}

// Where on the plane, in the tangents that its picture was drawn with, a ray from `eye` meets it.
core::Vec3 Meets(const xr::QuadPlane& plane, const XrPosef& eye, core::Vec3 ray) {
    const auto q = ds2::ProjectionRotation(plane.pose.orientation);
    const core::Vec3 middle{plane.pose.position.x, plane.pose.position.y, plane.pose.position.z};
    const auto from = core::Rotate(core::Conjugate(q), core::Vec3{eye.position.x, eye.position.y, eye.position.z} - middle);
    const auto way = core::Rotate(core::Conjugate(q), core::Rotate(ds2::ProjectionRotation(eye.orientation), ray));
    const float far_off = from.z / -way.z;
    return {2 * render::Backdrop::kReachX * (from.x + far_off * way.x) / plane.width,
            2 * render::Backdrop::kReachY * (from.y + far_off * way.y) / plane.height, far_off};
}

}  // namespace

int main() {
    // A head turned, tilted and off the middle of the room, 63 mm between its eyes.
    const auto look = core::Multiply(ds2::TurnYaw(50), core::Quat{std::sin(.15f), 0, 0, std::cos(.15f)});
    const auto apart = core::Rotate(look, {.0315f, 0, 0});
    xr::DrawnEyes drawn{};
    drawn.poses.emplace();
    for (int eye = 0; eye < 2; ++eye) {
        const float s = eye ? 1.f : -1.f;
        (*drawn.poses)[eye] = {{look.x, look.y, look.z, look.w}, {1 + s * apart.x, 1.7f + s * apart.y, -2 + s * apart.z}};
    }
    for (const float turn : {0.f, -4.f, 6.f}) {
        if (turn) {
            const auto q = core::Multiply(ds2::TurnYaw(turn), look);
            drawn.projection_turn = {{{q.x, q.y, q.z, q.w}, {q.x, q.y, q.z, q.w}}};
        }
        const auto plane = ds2::VrBackdrop::Behind(drawn);
        for (int eye = 0; eye < 2; ++eye) for (const float x : {-1.38f, 0.f, 1.38f}) for (const float y : {-1.4f, 1.4f}) {
            auto shown = (*drawn.poses)[eye];
            if (drawn.projection_turn) shown.orientation = (*drawn.projection_turn)[eye];
            const auto at = Meets(plane, shown, {x, y, -1});
            Check(at.z > 0 && std::abs(at.x - x) < .004f && std::abs(at.y - y) < .004f, "the plane goes on where the submitted picture ends");
        }
        Check(xr::IsValidOverlay(plane, render::Backdrop::kSize, render::Backdrop::kSize), "the plane can be submitted");
    }

    // A session whose card refused the picture, or a frame without a stereo picture, leaves nothing behind the eyes.
    ds2::VrBackdrop none;
    xr::Overlay old{};
    drawn.under = &old;
    none.Follow(drawn, nullptr, 7, 1);
    Check(!drawn.under, "nothing stays behind from the frame before");
    return 0;
}
