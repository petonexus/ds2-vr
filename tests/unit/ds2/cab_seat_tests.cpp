// The driver's seat after getting into the truck with both eyes: where the eyes sit.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

#include "ds2/steady_camera.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "cab seat: %s\n", why);
    std::exit(1);
}

bool Near(double a, double b, double within) { return std::abs(a - b) < within; }

const decima::BodyFrame kDriver{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

// The game's camera at this place beside the driver's root, some degrees down.
decima::ViewFrustum Camera(double x, double y, double z, float down) {
    const float a = down * std::numbers::pi_v<float> / 180;
    decima::ViewFrustum view{};
    view.position = {x, y, z};
    view.axis_forward = {0, std::cos(a), -std::sin(a)};
    view.axis_right = {1, 0, 0};
    view.axis_up = {0, std::sin(a), std::cos(a)};
    view.near_plane = .2f;
    view.far_plane = 1000;
    view.top = .084f;
    view.bottom = -.084f;
    view.right = .2f;
    view.left = -.2f;
    return view;
}

// S069 / 003 truckexit: getting in with both eyes left the native camera 25 cm behind the driver's root, and lower
// the more it looked down. The mod's seat was not taken, so the view rode on the game's camera, 25 cm back.
void TheSeatAfterGettingInIsTheSeatBefore() {
    const auto sit = [](double x, double y, double z, float down) {
        ds2::SteadyCamera steady;
        steady.Follow(Camera(x, y, z, down), kDriver, {}, 0, true, 1, 7, ds2::CameraPosture::Truck);
        return steady.Follow(Camera(x, y, z - .1, down), kDriver, {}, 0, true, 1.03, 7, ds2::CameraPosture::Truck).position;
    };
    const auto first = sit(.022, -.048, .983, 8);
    for (const auto& after : {sit(-.043, -.253, .983, 8), sit(-.043, -.253, .93, 32), sit(-.043, -.253, .855, 72)})
        Check(Near(first[0], after[0], .001) && Near(first[1], after[1], .001) && Near(first[2], after[2], .02),
              "the eyes come back to the same place over the driver, wherever the native camera stays and looks");
}

// He takes the seat looking at the door, a quarter turn from the truck's front. With the game's cut-in that turn fell in a gap of the
// view. Without it the view turned by itself before his eyes, at up to 120 degrees a second.
void TheViewComesToTheFrontInTheDark() {
    constexpr double kFrame = 1 / 15.;  // a slow game
    ds2::SteadyCamera steady;
    const core::Pose head{{0, .70710678f, 0, .70710678f}, {}};  // a quarter to the left
    double now = 1;
    const auto facing = [&](ds2::CameraPosture posture) {
        auto camera = Camera(0, 0, 1, 8);
        camera.axis_forward = {-1, 0, 0};  // the game's camera looks where he does
        const auto view = steady.Follow(camera, kDriver, posture == ds2::CameraPosture::Truck ? head : core::Pose{}, 0, true, now, 7, posture);
        return std::atan2(-view.axis_forward[0], view.axis_forward[1]) * 180 / std::numbers::pi_v<float>;
    };
    for (int i = 0; i < 10; ++i, now += kFrame) facing(ds2::CameraPosture::OnFoot);
    float before = facing(ds2::CameraPosture::OnFoot), darkest = 1;
    Check(std::abs(before - 90) < 1 && steady.cab_light(now) == 1, "on foot his neutral view stands a quarter from the truck's front");
    int turns = 0;
    double light_again = 0;
    const double sat = now += kFrame;
    for (; now < sat + 1.2; now += kFrame) {
        const float shown = steady.cab_light(now), front = facing(ds2::CameraPosture::Truck);
        if (std::abs(front - before) > .5f) {
            ++turns;
            Check(shown == 0, "the view only turns while nothing is seen");
            Check(std::abs(front) < .5f, "and then the whole way at once");
            Check(steady.cab_light(now + .19) == 0, "it stays dark until the turned picture is there");
        }
        before = front;
        darkest = std::min(darkest, steady.cab_light(now));
        if (turns && !light_again && steady.cab_light(now) == 1) light_again = now - sat;
    }
    Check(turns == 1 && darkest == 0, "he ends up before the truck's front");
    Check(light_again > 0 && light_again < .75, "and sees again after three quarters of a second at most");
}

void TheLightAlwaysComesBack() {
    ds2::CabTurn turn;
    Check(turn.Light(5) == 1 && !turn.Take(false, 5) && turn.Light(5.1) == 1, "nothing darkens without a turn");
    Check(!turn.Take(true, 6) && turn.Light(6.06) < .6f && turn.Light(6.13) == 0, "it darkens over the time of a fade");
    Check(turn.Light(6.99) == 0 && turn.Light(7.13) == 1, "a camera that stops does not leave the player in the dark");
    Check(!turn.Take(false, 6.05) && turn.Light(6.4) == 1, "nor does one that no longer wants the turn");
    Check(!turn.Take(true, 10) && turn.Take(true, 10.2) && turn.Light(10.46) == .5f, "the light is half back after a turn");
    Check(!turn.Take(true, 10.46) && turn.Light(10.46) <= .51f && turn.Light(10.53) == 0, "another turn darkens from there, without a flash");
}

}  // namespace

int main() {
    TheViewComesToTheFrontInTheDark();
    TheLightAlwaysComesBack();
    TheSeatAfterGettingInIsTheSeatBefore();
    std::puts("cab seat: ok");
}
