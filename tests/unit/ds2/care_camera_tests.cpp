// The view of the care action, which the game's own camera bends down over the pod.
#include "ds2/steady_camera.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

#include "decima/head_view.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "care camera: %s\n", why);
    std::exit(1);
}

constexpr float Radians(float degrees) { return degrees * std::numbers::pi_v<float> / 180; }
constexpr double kFrame = 0.03;

// The game's camera over the middle of a body, as `path` has it: some degrees to the left of +Y, and some down.
decima::ViewFrustum Camera(double x, double y, double z, float left, float below = 10) {
    const float a = Radians(left), east = -std::sin(a), north = std::cos(a);
    const float down = std::sin(Radians(below)), level = std::cos(Radians(below));
    const double ahead = 0.55 * static_cast<double>(below) / 80, lower = 0.21 * static_cast<double>(below) / 80;
    decima::ViewFrustum view{};
    view.position = {x + ahead * static_cast<double>(east), y + ahead * static_cast<double>(north), z - lower};
    view.axis_forward = {east * level, north * level, -down};
    view.axis_right = {north, -east, 0};
    view.axis_up = {east * down, north * down, level};
    view.near_plane = 0.2f;
    view.far_plane = 1000;
    view.top = 0.084f;
    view.bottom = -0.084f;
    view.right = 0.2f;
    view.left = -0.2f;
    return view;
}

decima::BodyFrame Body(double x, double y, double z) { return {{x, y, z}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}; }

// A head turned to the left.
core::Pose Head(float left) {
    const float y = Radians(left) / 2;
    return {{0, std::sin(y), 0, std::cos(y)}, {}};
}

bool Near(double a, double b, double within = 1e-5) { return std::abs(a - b) < within; }
bool Faces(const decima::ViewFrustum& view, float left) {
    const float a = Radians(left);
    return Near(view.axis_forward[0], -std::sin(a)) && Near(view.axis_forward[1], std::cos(a)) && view.axis_forward[2] == 0 &&
           Near(view.axis_right[0], std::cos(a)) && Near(view.axis_right[1], std::sin(a)) && view.axis_up[2] == 1;
}

void TheCareActionMovesNothing() {
    constexpr auto walking = ds2::CameraPosture::OnFoot, care = ds2::CameraPosture::Care;
    ds2::SteadyCamera camera;
    double at = 1;
    const auto body = Body(4, 2, 1);
    decima::ViewFrustum view;
    for (int i = 0; i < 90; ++i) view = camera.Follow(Camera(4, 2, 2.72, 0, 0), body, {}, 0, true, at += kFrame, 7, walking);
    const auto stood = view.position;
    for (int i = 0; i < 60; ++i) {
        const float part = std::min(1.f, static_cast<float>(i) / 20);
        auto bent = Camera(4, 2, 2.72 - .35 * static_cast<double>(part), 40 * part, 55 * part);
        bent.position[0] += .30 * static_cast<double>(part);  // away from where a look down would have it
        view = camera.Follow(bent, body, {}, 0, true, at += kFrame, 7, care);
        Check(Faces(view, 0) && Near(view.position[0], stood[0]) && Near(view.position[1], stood[1]) && Near(view.position[2], stood[2], .01),
              "the view neither tilts nor turns nor goes down with the game's camera");
        Check(camera.placed(), "and stays the body's");
        Check(!camera.crouched(at), "nor does the bend say that the player crouches");
    }
    core::Pose low{};
    low.position.y = -.30f;
    for (int i = 0; i < 30; ++i) view = camera.Follow(Camera(4, 2, 2.37, 40, 55), body, low, 0, true, at += kFrame, 7, care);
    Check(Near(decima::TrackHead(view, low)->position[2], stood[2] - .30, .01), "a player who bends goes down as far as he does");
    for (int i = 0; i < 60; ++i) view = camera.Follow(Camera(4, 2, 2.72, 0, 0), body, {}, 0, true, at += kFrame, 7, walking);
    Check(Faces(view, 0) && Near(view.position[2], stood[2], .01), "and the walk after it goes on from there");
}

// The game's camera, bent over the pod and turned to where the body faces, by a share of the whole way.
decima::ViewFrustum Bent(double part) {
    const float share = static_cast<float>(part);
    auto camera = Camera(4, 2, 2.72 - .35 * part, 20 * share, 55 * share);
    camera.position[0] += .30 * part;
    return camera;
}

struct Stood {
    ds2::SteadyCamera camera;
    double at = 1;
    decima::BodyFrame body = Body(4, 2, 1);
    decima::ViewFrustum view, first;
    Stood() {
        for (int i = 0; i < 90; ++i) Step(Camera(4, 2, 2.72, 0, 0), ds2::CameraPosture::OnFoot);
        first = view;
    }
    void Step(const decima::ViewFrustum& game, ds2::CameraPosture posture, const core::Pose& head = {}, std::uint64_t stream = 7, bool steered = true) {
        view = camera.Follow(game, body, head, 0, steered, at += kFrame, stream, posture);
    }
    void Same(const char* why) const {
        Check(Faces(view, 0) && Near(view.position[0], first.position[0]) && Near(view.position[1], first.position[1]) &&
              Near(view.position[2], first.position[2], .02), why);
    }
};

// He looks aside, opens a menu for a while and comes back, with the same stream of the head or a new one.
void AMenuInTheMiddle() {
    for (const std::uint64_t stream : {7u, 8u}) for (const double away : {.3, 1.5, 20.}) {
        Stood p;
        for (int i = 0; i < 40; ++i) p.Step(Bent(std::min(1., i / 20.)), ds2::CameraPosture::Care, Head(60));
        p.at += away;
        for (int i = 0; i < 40; ++i) {
            p.Step(Bent(1), ds2::CameraPosture::Care, Head(60), stream);
            p.Same("after a menu the view is where it was, as high and to the same side");
        }
    }
    Stood p;
    for (int i = 0; i < 40; ++i) {
        p.Step(Bent(std::min(1., i / 20.)), ds2::CameraPosture::Care, Head(60), 7, i % 4 != 0);
        p.Same("a moment without the head's lease does not turn it either");
    }
}

// The action is over before the game's camera has come back up.
void TheWayBack() {
    Stood p;
    for (int i = 0; i < 40; ++i) p.Step(Bent(1), ds2::CameraPosture::Care);
    for (int i = 0; i < 60; ++i) {
        const double part = std::max(0., 1 - i / 25.);
        auto camera = Bent(part);
        const float ahead = std::sqrt(camera.axis_forward[0] * camera.axis_forward[0] + camera.axis_forward[1] * camera.axis_forward[1]);
        camera.axis_forward[0] = 0, camera.axis_forward[1] = ahead;  // the head steers it again
        p.Step(camera, ds2::CameraPosture::OnFoot);
        p.Same("the eyes wait for the game's camera to come up");
    }
    for (int i = 0; i < 60; ++i) p.Step(Camera(4, 2, 2.32, 0, 0), ds2::CameraPosture::OnFoot);
    Check(p.view.position[2] < p.first.position[2] - .3, "and a crouch after that is one");
    Stood low;
    for (int i = 0; i < 40; ++i) low.Step(Bent(1), ds2::CameraPosture::Care);
    for (int i = 0; i < 240; ++i) low.Step(Camera(4, 2, 2.32, 0, 0), ds2::CameraPosture::OnFoot);
    Check(low.view.position[2] < low.first.position[2] - .3, "nor do they wait for ever for a camera that stays low");
    Stood crouch;
    for (int i = 0; i < 40; ++i) crouch.Step(Bent(1), ds2::CameraPosture::Care);
    for (int i = 0; i < 10; ++i) crouch.Step(Camera(4, 2, 2.60, 0, 0), ds2::CameraPosture::OnFoot);
    crouch.Same("the eyes still wait");
    for (int i = 0; i < 20; ++i) crouch.Step(Camera(4, 2, std::max(2.32, 2.60 - .035 * i), 0, 0), ds2::CameraPosture::OnFoot);
    Check(crouch.view.position[2] < crouch.first.position[2] - .1, "but a player who crouches at once goes down as soon as in any crouch");
    Stood twice;
    for (int turn = 0; turn < 2; ++turn) {
        for (int i = 0; i < 40; ++i) twice.Step(Bent(1), ds2::CameraPosture::Care);
        for (int i = 0; i < 28; ++i) {
            twice.Step(Camera(4, 2, 2.40 + .04 * std::max(0, i - 20), 0, 0), ds2::CameraPosture::OnFoot);
            twice.Same("a second action is as calm at its end as the first");
        }
        twice.Step(Camera(4, 2, 2.72, 0, 0), ds2::CameraPosture::OnFoot);
    }
}

// A care action that nobody saw begin, or that begins long after the last step, takes the height that the game gives.
void WithoutAStandingHeight() {
    ds2::SteadyCamera camera;
    const auto body = Body(4, 2, 1);
    const auto view = camera.Follow(Camera(4, 2, 2.72, 0, 0), body, {}, 0, true, 1, 7, ds2::CameraPosture::Care);
    Check(view.position[2] > 2.2 && view.position[2] < 3 && !camera.crouched(1), "the eyes are over the body, and nobody crouches");
}

}  // namespace

int main() {
    TheCareActionMovesNothing();
    AMenuInTheMiddle();
    TheWayBack();
    WithoutAStandingHeight();
    std::puts("care camera: ok");
}
