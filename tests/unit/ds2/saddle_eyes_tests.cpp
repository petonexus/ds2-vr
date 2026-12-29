// The view from a motorcycle seat.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <optional>
#include <utility>

#include "ds2/player_fit.h"
#include "ds2/steady_camera.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "saddle eyes: %s\n", why);
    std::exit(1);
}

constexpr double kFrame = 1 / 45.;
constexpr float kHead = 1.55f;  // of the game's rider over his root
constexpr auto kStands = static_cast<float>(core::SteadyEye::kStanding);  // where the eyes rest over that

constexpr float Radians(float degrees) { return degrees * std::numbers::pi_v<float> / 180; }

// A root that leans to the right by `roll` and with the nose down by `pitch`, as the motorcycle under it does.
decima::BodyFrame Rider(double x, double y, double z, float roll, float pitch = 0) {
    const float r = Radians(roll), p = Radians(pitch);
    const core::Vec3 forward{0, std::cos(p), -std::sin(p)}, above{0, std::sin(p), std::cos(p)}, side{1, 0, 0};
    return {{x, y, z}, side * std::cos(r) - above * std::sin(r), forward, above * std::cos(r) + side * std::sin(r)};
}

// The game's camera at a place in the axes of that rider. It looks along +Y, level.
decima::ViewFrustum Camera(const decima::BodyFrame& rider, core::Vec3 at) {
    const auto off = rider.right * at.x + rider.forward * at.y + rider.up * at.z;
    decima::ViewFrustum view{};
    view.position = {rider.position[0] + off.x, rider.position[1] + off.y, rider.position[2] + off.z};
    view.axis_forward = {0, 1, 0};
    view.axis_right = {1, 0, 0};
    view.axis_up = {0, 0, 1};
    view.near_plane = .2f;
    view.far_plane = 1000;
    view.top = .084f, view.bottom = -.084f, view.right = .2f, view.left = -.2f;
    return view;
}

struct Ride {
    ds2::SteadyCamera steady;
    double now = 1;
    std::optional<std::array<double, 3>> last;
    double step = 0;  // the longest way of the eyes in one frame

    core::Vec3 Frame(const decima::BodyFrame& rider, core::Vec3 head = {0, 0, kHead}, double seconds = kFrame, float raised = 0) {
        const auto view = steady.Follow(Camera(rider, head), rider, {}, 0, false, now += seconds, 7, ds2::CameraPosture::Rider, 0, raised);
        if (last) step = std::max(step, std::hypot(view.position[0] - (*last)[0], view.position[1] - (*last)[1], view.position[2] - (*last)[2]));
        last = view.position;
        return rider.Point(view.position);
    }
    core::Vec3 Upright(int frames = 90) {
        core::Vec3 seat{};
        for (int i = 0; i < frames; ++i) seat = Frame(Rider(0, 0, 0, 0));
        step = 0;
        return seat;
    }
};

float Off(core::Vec3 a, core::Vec3 b) { return core::Length(a - b); }

// From about 5 degrees on the game's camera was no longer over the root in the world, and the view fell back to it in one frame.
void TheEyesLeanWithTheSeat() {
    // Check both the default seat height and the original game height.
    const auto saved = ds2::PlayerFit();
    for (const float lower : {.09f, 0.f}) {
        core::Fit fit;
        if (lower == 0) fit.Set(core::FitKey::MotorcycleSeat, 0);
        ds2::SetPlayerFit(fit);
        for (const auto [pitch, most] : {std::pair{0.f, 30.f}, {0.f, -30.f}, {18.f, 30.f}, {18.f, -30.f}, {-18.f, 30.f}, {-18.f, -30.f}}) {
            Ride ride;
            const auto seat = ride.Upright();
            Check(std::abs(seat.x) < .01f && std::abs(seat.y - .20f) < .01f && std::abs(seat.z - kStands + lower) < .01f,
                  "he sits over the bar on a level road, as high as he set it");
            float worst = 0;
            for (int i = 0; i < 220; ++i) {
                const float part = std::clamp(std::sin(static_cast<float>(i) * .03f), 0.f, 1.f);
                worst = std::max(worst, Off(ride.Frame(Rider(0, 0, 0, most * part, pitch * part)), seat));
            }
            Check(worst < .08f, "the eyes keep their place over a seat that leans");
            Check(ride.step < .05, "and never jump on the way");
            Check(ride.steady.placed(), "the view stays the rider's own");
        }
    }
    ds2::SetPlayerFit(saved);
}

// The rider of the game bends over the bar as he speeds up, and looks into the bend.
void TheHeadOfTheGameDoesNotMoveHim() {
    Ride ride;
    const auto seat = ride.Upright();
    for (int i = 0; i < 90; ++i) {
        const float part = std::min(1.f, static_cast<float>(i) / 20);
        const auto eyes = ride.Frame(Rider(0, 0, 0, 12), {.10f * part, .45f * part, kHead - .30f * part});
        if (i > 45) Check(Off(eyes, seat) < .02f, "the eyes stay where he sat down");
    }
    Check(!ride.steady.crouched(ride.now).has_value(), "nobody crouches on a motorcycle");
}

void JoltsAreEased() {
    Ride ride;
    const auto seat = ride.Upright();
    const double before = (*ride.last)[0];
    double most = 0;
    for (int i = 0; i < 90; ++i) {
        const auto eyes = ride.Frame(Rider(0, 0, 0, i % 2 ? 1.5f : -1.5f));
        most = std::max(most, std::abs((*ride.last)[0] - before));
        Check(Off(eyes, seat) < .08f, "and the seat stays under him");
    }
    Check(most < .025, "the wheels shake the root by 4.5 cm at the eyes, and the view by less");
}

// Include a frame that takes at least 100 ms.
void ASlowFrameKeepsTheSeat() {
    Ride ride;
    const auto seat = ride.Upright();
    for (int i = 0; i < 30; ++i) ride.Frame(Rider(0, 0, 0, 20));
    for (const double seconds : {.11, .20, .45, 1.2}) {
        Check(Off(ride.Frame(Rider(0, 0, 0, 20), {.1f, .3f, 1.3f}, seconds), seat) < .02f, "the seat outlives a slow frame");
        for (int i = 0; i < 10; ++i) ride.Frame(Rider(0, 0, 0, 20));
    }
}

// His trunk grows to his own size in the saddle, and the game's camera goes up with it.
void TheGrownTrunkDoesNotLiftTheSeat() {
    Ride ride;
    const auto seat = ride.Upright();
    for (int i = 0; i < 90; ++i) {
        const float raised = .18f * std::min(1.f, static_cast<float>(i) / 15);
        Check(Off(ride.Frame(Rider(0, 0, 0, 0), {0, 0, kHead + raised}, kFrame, raised), seat) < .02f, "the eyes stay as the chest comes up");
    }
}

void AFarCameraIsNotHis() {
    Ride ride;
    ride.Upright();
    ride.Frame(Rider(0, 0, 0, 0), {0, -6, 2});
    Check(!ride.steady.placed(), "a camera behind the motorcycle keeps its own place");
}

}  // namespace

int main() {
    TheEyesLeanWithTheSeat();
    TheHeadOfTheGameDoesNotMoveHim();
    JoltsAreEased();
    ASlowFrameKeepsTheSeat();
    TheGrownTrunkDoesNotLiftTheSeat();
    AFarCameraIsNotHis();
}
