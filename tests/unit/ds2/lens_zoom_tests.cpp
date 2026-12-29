// A zoom of the player's own view must not take the pair away: the eyes bring their own lens, so the renderer keeps the first.
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ds2/steady_camera.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "lens zoom: %s\n", why);
    std::exit(1);
}

decima::ViewFrustum Zoomed(decima::ViewFrustum view, float zoom) {
    for (float* edge : {&view.top, &view.bottom, &view.left, &view.right}) *edge *= zoom;
    return view;
}

}  // namespace

int main() {
    decima::ViewFrustum first{};
    first.near_plane = 0.2f;
    first.far_plane = 1000;
    first.top = 0.084f;
    first.bottom = -0.084f;
    first.right = 0.2f;
    first.left = -0.2f;
    for (const float zoom : {0.5f, 2.f, 0.25f, 4.f}) {
        auto plain = Zoomed(first, zoom), own = plain;
        const auto before = plain;
        Check(!ds2::KeepLens(plain, first) && plain == before, "the plain rule keeps to the tenth the game narrows its lens by");
        Check(ds2::KeepLens(own, first, ds2::CameraUse::Player) && own == first, "a zoom of the player's own view goes back to the first lens");
    }
    for (const float zoom : {0.1f, 10.f, 0.f, -1.f}) {
        auto far = Zoomed(first, zoom);
        const auto before = far;
        Check(!ds2::KeepLens(far, first, ds2::CameraUse::Player) && far == before, "a lens too far from the first is another camera");
    }
    // Behind the scope of a gun, as the game set it in S043/004.
    for (const float zoom : {0.032679f, 0.5f, 1.f}) {
        auto scoped = Zoomed(first, zoom);
        scoped.near_plane = 0.01f;
        auto other = scoped;
        const auto before = scoped;
        Check(!ds2::KeepLens(other, first, ds2::CameraUse::Player) && other == before, "without such a gun it is another camera");
        Check(ds2::KeepLens(scoped, first, ds2::CameraUse::Scope) && scoped == first, "the game's lens of a scope goes back to the first");
        // What the game then builds its camera from: its own frustum, with the mod's camera and lens in it.
        scoped.axis_right = {1, 0, 0}, scoped.axis_forward = {0, 1, 0}, scoped.axis_up = {0, 0, 1};
        alignas(16) std::array<std::byte, 0x60> native{};
        std::memcpy(native.data() + 0x40, &before.near_plane, sizeof before.near_plane);
        const auto built = decima::CopyFrustumWithHeadPose(native.data(), {}, &scoped);
        const auto read = built ? decima::ReadViewFrustum(built->bytes.data()) : std::nullopt;
        Check(read && *read == built->view && read->near_plane == first.near_plane && read->right == first.right, "the game draws with the first lens");
        other.far_plane *= .5f;
        Check(!ds2::KeepLens(other, first, ds2::CameraUse::Scope), "a gun with a scope takes no other camera's lens");
    }
    // The planes, the projection and the proportions stay a different camera however the view is owned.
    for (const auto change : {+[](decima::ViewFrustum& view) { view.near_plane *= 0.5f; },
                              +[](decima::ViewFrustum& view) { view.far_plane *= 0.5f; },
                              +[](decima::ViewFrustum& view) { view.projection_mode = 1; },
                              +[](decima::ViewFrustum& view) { view.left *= 0.5f; },
                              +[](decima::ViewFrustum& view) { view.top *= 0.9f; }}) {
        auto other = Zoomed(first, 0.5f);
        change(other);
        const auto before = other;
        Check(!ds2::KeepLens(other, first, ds2::CameraUse::Player) && other == before, "another kind of lens is another camera, zoomed or not");
    }
}
