#include "ds2/steady_camera.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <optional>

#include "core/stance.h"
#include "decima/head_view.h"
#include "ds2/player_fit.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "steady camera: %s\n", why);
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

// A head turned to the left, and then up.
core::Pose Head(float left, float up) {
    const float y = Radians(left) / 2, x = Radians(up) / 2;
    return {core::Multiply({0, std::sin(y), 0, std::cos(y)}, {std::sin(x), 0, 0, std::cos(x)}), {}};
}

bool Near(double a, double b, double within = 1e-5) { return std::abs(a - b) < within; }
bool Faces(const decima::ViewFrustum& view, float left) {
    const float a = Radians(left);
    return Near(view.axis_forward[0], -std::sin(a)) && Near(view.axis_forward[1], std::cos(a)) && view.axis_forward[2] == 0 &&
           Near(view.axis_right[0], std::cos(a)) && Near(view.axis_right[1], std::sin(a)) && view.axis_up[2] == 1;
}

void OverTheBody() {
    ds2::SteadyCamera steady;
    auto view = steady.Follow(Camera(100, 50, 11.73, 0), Body(100, 50, 10), {}, 0, false, 1);
    Check(Faces(view, 0), "the tilt of the game's camera goes, and its heading stays");
    Check(Near(view.position[0], 100) && Near(view.position[1], 50) && Near(view.position[2], 11.72) && view.near_plane == 0.2f,
          "the eyes are over the body, at the height of standing, with the same lens");
    for (int i = 1; i < 60; ++i) {
        const double at = 100 + 0.03 * i, bob = 1.62 + 0.05 * std::sin(0.4 * i);
        view = steady.Follow(Camera(at, 50, 10 + bob, 0), Body(at, 50, 10), {}, 0, false, 1 + kFrame * i);
        Check(Near(view.position[0], at) && Near(view.position[2], 11.72), "a walk moves the view forward without its bob");
    }
    const auto away = Camera(110, 50, 12.4, 0);
    Check(steady.Follow(away, Body(100, 50, 10), {}, 0, false, 2.8).position == away.position &&
              steady.Follow(away, {}, {}, 0, false, 2.83).position == away.position,
          "a camera that is not over the body, or has none, keeps its place");
}

void TheHeadTurnsTheGame() {
    ds2::SteadyCamera steady;
    const auto body = Body(0, 0, 0);
    double now = 5;
    float turned = 0;
    const auto follow = [&](float game, const core::Pose& head, bool steered) {
        return steady.Follow(Camera(0, 0, 1.72, game), body, head, turned, steered, now += kFrame);
    };
    auto view = follow(30, {}, false);
    Check(Faces(view, 30), "the view starts where the game looks");
    const auto at = view.position;
    const auto look = ds2::LookOf(view, Head(50, -20));
    Check(Near(look.heading, Radians(80)) && Near(look.pitch, Radians(-20)), "a head to the left looks to the left of the view, and down");
    view = follow(80, Head(50, -20), true);
    Check(Faces(view, 30) && Near(view.position[0], at[0]) && Near(view.position[1], at[1]),
          "the game turns with the head, and the neutral view neither turns nor moves");
    view = steady.Follow(Camera(0, 0, 1.72, 80, 80), body, Head(50, -80), 0, true, now += kFrame);
    Check(Near(view.position[0], at[0]) && Near(view.position[1], at[1]) && Near(view.position[2], at[2]),
          "the game moves its camera as it looks down, and the view stays");
    for (int i = 0; i < 100; ++i) {
        view = steady.Follow(Camera(0, 0, 1.6, 80, 80), body, Head(50, -80), 0, true, now += kFrame);
        Check(Near(view.position[2], at[2]), "nor does it take a walk with the eyes on the feet for a crouch");
    }
    view = follow(90, Head(50, -20), false);
    Check(Faces(view, 40), "a turn of the game's own turns the view");
    for (const float up : {-89.f, -90.f, 89.f}) {
        const auto steep = ds2::LookOf(view, Head(50, up));
        Check(Near(steep.heading, Radians(90), 1e-3) && Near(steep.pitch, Radians(up), 1e-3), "straight down or up the heading holds");
    }
    turned = 45;
    view = follow(90, Head(50, -20), true);
    Check(Faces(view, -5) && Near(ds2::LookOf(view, Head(50, -20)).heading, Radians(45)), "the stick turns the neutral view to the right");
    turned = 0;
    view = follow(45, Head(50, -20), true);
    Check(Faces(view, 40), "and back");
    const auto around = ds2::LookOf(view, Head(170, 0));
    Check(Near(around.heading, Radians(-150)), "a heading stays within half a turn");

    now += 1;  // a menu, with the headset turned meanwhile
    view = follow(84, Head(-20, 0), false);
    Check(Faces(view, 110) && Near(ds2::LookOf(view, Head(-20, 0)).heading, Radians(90)),
          "after a menu the player looks where they did, however the head is turned and the game's camera swung");
    now += 1;  // another place
    view = follow(-60, Head(-20, 0), false);
    Check(Near(ds2::LookOf(view, Head(-20, 0)).heading, Radians(-60)), "or where the game put them");
}

void SlowFrames() {
    const auto body = Body(0, 0, 0);
    const auto after = [&](double seconds, float game, float turned, bool steered, std::uint64_t first, std::uint64_t next) {
        ds2::SteadyCamera steady;
        steady.Follow(Camera(0, 0, 1.72, 0), body, {}, 0, true, 1, first);
        const auto head = Head(10, 0);
        const auto view = steady.Follow(Camera(0, 0, 1.72, game), body, head, turned, steered, 1 + seconds, next);
        return ds2::LookOf(view, head).heading;
    };
    Check(Near(after(0.33, 10, 0, true, 7, 7), Radians(10)), "a slow frame still turns with the head");
    Check(Near(after(0.50, 10, 0, true, 7, 7), Radians(10)), "the last fresh game frame still takes a turn");
    Check(Near(after(0.25, 0, 45, true, 7, 7), Radians(-35)), "a slow frame still takes a turn of the stick");
    Check(Near(after(0.33, 10, 0, true, 7, 8), 0), "a new stream after a short menu keeps the old look");
    Check(Near(after(0.33, 10, 0, true, 0, 0), 0) && Near(after(0.33, 10, 0, true, 7, 0), 0) &&
              Near(after(0.33, 10, 0, true, 0, 7), 0), "both frames need a fresh head in the same stream");
    Check(Near(after(0.33, 10, 0, false, 7, 7), 0), "a gap without steering keeps the old look");
    Check(Near(after(0.51, 10, 0, true, 7, 7), 0), "a stale game frame still breaks continuity");
    Check(Near(after(0.33, -90, 0, true, 7, 7), Radians(-90)), "the game can still turn the player elsewhere");
}

// The headset moves the eyes *after* the camera has followed the body. Test their final height, including both moves.
void TheHeadCrouchesInTheRoom() {
    ds2::SteadyCamera steady;
    const auto body = Body(0, 0, 0);
    double now = 9;
    const auto follow = [&](double eyes, float head_height) {
        core::Pose head{};
        head.position.y = head_height;
        const auto neutral = steady.Follow(Camera(0, 0, eyes, 0), body, head, 0, false, now += kFrame);
        return decima::TrackHead(neutral, head).value();
    };
    Check(!steady.crouched(now), "nothing is known before the first frame");
    Check(Near(follow(1.72, 0).position[2], 1.72) && steady.crouched(now) == std::optional(false), "standing, with the head at rest");
    double view = 0;
    for (int i = 0; i < 100; ++i) {
        const double eyes = 1.72 - 0.52 * std::min(1.0, i / 15.0);
        view = follow(eyes, -0.4f).position[2];
        Check(view >= 1.18 && view <= 1.321, "a 40 cm bend and a 52 cm crouch never lower the eyes by 92 cm");
    }
    Check(Near(view, 1.2, 0.05), "a head 40 cm down goes down with the game's crouch");
    Check(steady.crouched(now) == std::optional(true), "the game's crouch is known");
    Check(!steady.crouched(now + 0.5), "and not for long if the frames stop");
    for (int i = 0; i < 20; ++i) view = follow(1.2, -0.2f).position[2];
    Check(Near(view, 1.2, 0.05), "a head that rises a little leaves the view down");
    for (int i = 0; i < 100; ++i) view = follow(1.72, 0).position[2];
    Check(Near(view, 1.72, 0.02), "and one that is up stands the view with the game");
    steady.Follow(Camera(0, 0, 1.2, 0), {}, {}, 0, false, now += kFrame);
    Check(!steady.crouched(now), "and a camera without a body says nothing of a crouch");
    Check(Near(follow(1.34, -0.45f).position[2], 1.27), "a deeper physical crouch still reaches below the animation");
    Check(Near(follow(1.34, 0).position[2], 1.34), "the stick alone lowers the eyes by the entire animation");
    Check(Near(follow(1.34, 0.05f).position[2], 1.39), "a head above its neutral height can still rise");
}

void StandWithTheHead() {
    ds2::SteadyCamera steady;
    double now = 1;
    const auto follow = [&](double game, float below, std::uint64_t stream = 7) {
        core::Pose head{};
        head.position.y = -below;
        const auto neutral = steady.Follow(Camera(0, 0, game, 0), Body(0, 0, 0), head, 0, true, now += kFrame, stream);
        return decima::TrackHead(neutral, head)->position[2];
    };
    for (float depth : {0.36f, 0.67f, 1.05f}) {
        follow(1.82, 0);
        for (int i = 0; i < 90; ++i) follow(1.28, depth);
        double last = follow(1.28, depth);
        Check(Near(last, 1.72 - std::max<double>(0.44, depth), 0.03), "a held bend goes with the lower of the two heads");
        for (int step = 9; step >= 0; --step) {
            const auto next = follow(1.28, depth * step / 10);
            Check(next > last + 0.02 && next - last < 0.13, "the eyes follow each step back up before the animation stands");
            last = next;
        }
        Check(Near(last, 1.72, 0.01) && steady.crouched(now).value(), "the head is up while the game still needs to stand");
        for (int i = 0; i < 100; ++i)
            Check(Near(follow(i < 6 ? 1.28 : 1.82, 0), 1.72, 0.02), "a delayed rise does not dip or rebound past standing");
    }
    for (int i = 0; i < 90; ++i) follow(1.28, 0.5f);
    for (int i = 0; i < 100; ++i) follow(1.28, 0);
    Check(Near(follow(1.28, 0), 1.28, 0.03), "a game that stayed crouched wins back the view");
    for (int i = 0; i < 40; ++i) follow(1.28, 0.5f);
    Check(Near(follow(1.28, 0), 1.28, 0.03), "a bend over a stick crouch does not lift it");
    for (int i = 0; i < 100; ++i) follow(1.82, 0);
    for (int i = 0; i < 90; ++i) follow(1.28, 0.5f);
    Check(Near(follow(1.28, 0, 8), 1.28, 0.03), "a new stream has no rise to finish");
}

// The player's fit lifts or lowers the eyes over the body, in centimetres, and the standard fit leaves them be.
void TheFitMovesTheEyes() {
    const auto standard = ds2::PlayerFit();
    const auto at = [](double ground) {
        ds2::SteadyCamera steady;
        return steady.Follow(Camera(100, 50, ground + 1.73, 0), Body(100, 50, ground), {}, 0, false, 1);
    };
    const auto set = [](float height) {
        auto fit = ds2::PlayerFit();
        fit.Set(core::FitKey::CameraHeight, height);
        ds2::SetPlayerFit(fit);
    };
    Check(Near(at(10).position[2], 11.72), "with the standard fit the eyes are at the height of standing");
    set(20);
    const auto higher = at(10);
    Check(Near(higher.position[2], 11.92) && Near(higher.position[0], 100) && Near(higher.position[1], 50),
          "20 cm more lifts the eyes by 20 cm, and moves nothing else");
    set(-20);
    Check(Near(at(10).position[2], 11.52), "and 20 cm less lowers them");
    const auto away = Camera(110, 50, 12.4, 0);
    ds2::SteadyCamera steady;
    Check(steady.Follow(away, Body(100, 50, 10), {}, 0, false, 1).position == away.position,
          "a camera that is not over the body keeps its place, whatever the fit");
    ds2::SetPlayerFit(standard);
}

// The fit's crouch depth decides when the body feed crouches the game, not where the view rests: a head down 20 cm, above
// or below that line, still goes down with the game's crouch.
void TheFitSetsHowDeepTheHeadGoes() {
    const auto standard = ds2::PlayerFit();
    const auto after = [](float depth) {
        auto fit = ds2::PlayerFit();
        fit.Set(core::FitKey::CrouchDepth, depth);
        ds2::SetPlayerFit(fit);
        ds2::SteadyCamera steady;
        double now = 20;
        const auto follow = [&](double eyes, float head_height) {
            core::Pose head{};
            head.position.y = head_height;
            return steady.Follow(Camera(0, 0, eyes, 0), Body(0, 0, 0), head, 0, false, now += kFrame);
        };
        follow(1.72, 0);
        double view = 0;
        for (int i = 0; i < 100; ++i) view = follow(1.2, -0.2f).position[2] - 0.2;  // the final eyes, including the head
        return view;
    };
    Check(Near(after(25), 1.2, 0.02), "a head 20 cm down is not down at 25 cm: the view goes with the game's crouch");
    Check(Near(after(15), 1.2, 0.02), "and is down at 15 cm: the view goes with it all the same");
    ds2::SetPlayerFit(standard);
}

// The room's head is placed 10 cm ahead of the body (core::Stance): the view moves it back over the body, level, so a head
// that looks ahead has its eyes above the middle of the body and the shoulders at its sides.
void TheEyesStandOverTheBody() {
    core::Pose rest{};
    core::Stance stance;
    stance.Update(rest, 0, 0, 0);
    const auto stood = stance.OverTheBody(rest);
    Check(Near(stood.position.x, 0) && Near(stood.position.y, 0) && Near(stood.position.z, 0),
          "the eyes stand over the body, not 10 cm ahead of it");
    rest.position = {0.045f, 0.3f, -0.15f};
    rest.orientation = Head(0, 20).orientation;
    const auto moved = stance.OverTheBody(rest);
    Check(Near(moved.position.x, 0.045) && Near(moved.position.y, 0.3) && Near(moved.position.z, -0.15),
          "a head moved in the room keeps its sideways and upward moves, and stays 10 cm back along the body's forward");
    Check(moved.orientation.x == rest.orientation.x && moved.orientation.w == rest.orientation.w, "and its turn");
}

void BesideTheNativeStandingHeight() {
    for (const double standing : {1.744, 1.790, 1.816}) {
        ds2::SteadyCamera steady;
        double at = 1;
        const auto follow = [&](double x, double game_height, float head_height, std::uint64_t stream = 7) {
            core::Pose head{};
            head.position.y = head_height;
            const auto neutral = steady.Follow(Camera(x, 0, game_height, 0, 0), Body(x, 0, 0), head, 0, true, at += kFrame, stream,
                                               ds2::CameraPosture::OnFoot);
            return decima::TrackHead(neutral, head)->position[2];
        };
        for (int i = 0; i < 90; ++i)
            Check(Near(follow(.03 * i, 1.60, 0), 1.72), "walk bob and step heights are not a standing reference");
        const double x = .03 * 89;
        for (int i = 0; i < 90; ++i) follow(x, standing, 0);
        Check(Near(follow(x, standing, 0), standing, 0.008), "still on foot, the eyes settle near this camera's standing height");
        for (int i = 0; i < 90; ++i) follow(x, 1.32, -.4f);
        Check(Near(follow(x, 1.32, -.4f), 1.32, .02), "standing calibration does not add height to a native crouch");
        for (int i = 0; i < 90; ++i) follow(x, standing, 0);
        Check(Near(follow(x, standing, 0, 8), standing, .008) && Near(follow(x, standing, 0, 9), standing, .008),
              "new head streams use the same standing reference without accumulating height");
    }
}

void AStandingReferenceDoesNotLiftTheRider() {
    ds2::SteadyCamera walking, rider;
    constexpr auto on_foot = ds2::CameraPosture::OnFoot;
    constexpr auto riding = ds2::CameraPosture::Rider;
    constexpr double measured = 1.816;
    double at = 1;
    const auto body = Body(0, 0, 0);
    const auto foot = Camera(0, 0, measured, 0);
    const auto seat = Camera(0, .10, 1.64, 0);
    for (int i = 0; i < 130; ++i)
        walking.Follow(foot, body, {}, 0, true, at += kFrame, 7, on_foot);
    Check(Near(walking.Follow(foot, body, {}, 0, true, at += kFrame, 7, on_foot).position[2], measured, .008),
          "the walking camera first measures its standing height");
    for (int i = 0; i < 80; ++i) {
        at += kFrame;
        core::Pose head{};
        head.position.y = i < 20 ? 0 : -.55f;
        head.position.z = i < 20 ? 0 : -.16f;
        const auto calibrated = walking.Follow(seat, body, head, 0, false, at, 7, riding);
        const auto control = rider.Follow(seat, body, head, 0, false, at, 7, riding);
        Check(Near(calibrated.position[2], control.position[2], .001),
              "the learned standing height must not change the rider's level or room-scale travel");
    }
    Check(Near(walking.Follow(foot, body, {}, 0, true, at += kFrame, 8, on_foot).position[2], measured, .008),
          "dismounting returns directly to the measured standing height");
}

void RestReturnsToEyesWithoutReportingACrouch() {
    ds2::SteadyCamera camera;
    constexpr auto walking = ds2::CameraPosture::OnFoot;
    constexpr auto resting = ds2::CameraPosture::Rest;
    const auto body = Body(0, 0, 0);
    const auto standing = Camera(0, 0, 1.7842, 0);
    double now = 76;
    for (int i = 0; i < 200; ++i)
        camera.Follow(standing, body, {}, 0, true, now += kFrame, 1, walking);
    // In the slope replay the native view took over, then returned near the body while action 8 continued.
    const auto seat = Camera(.0003, .0001, 1.3409, -86.96f, 10.05f);
    now += 3.07;
    const auto resumed = camera.Follow(seat, body, {}, 0, false, now, 2, resting);
    Check(Near(resumed.position[2], 1.3409), "the first tracked rest frame keeps the native pitch-corrected height");
    Check(!camera.crouched(now).has_value(), "native rest cannot confirm the control's requested crouch");
    for (int i = 0; i < 35; ++i)
        camera.Follow(seat, body, {}, 0, false, now += kFrame, 2, resting);
    Check(!camera.crouched(now).has_value(), "a sustained rest does not become a crouch report");
    const auto returned = camera.Follow(standing, body, {}, 0, true, now + .3, 3, walking);
    Check(Near(returned.position[2], 1.7842, .008), "a new standing stream reuses the learned on-foot reference");
    Check(camera.crouched(now + .3) == std::optional(false), "native basic posture can report standing again");
    camera.Follow(seat, body, {}, 0, true, now + .6, 3, walking);
    Check(camera.crouched(now + .6) == std::optional(true), "ordinary native crouch at the same height still reports as a crouch");
}

void ASeatEndsOnlyThePendingHeightBlend() {
    using ds2::CameraPosture;
    constexpr double dt = 1. / 45, standing = 1.8092;
    const auto body = Body(0, 0, 0);
    const auto foot = Camera(0, 0, standing, 0, 0);
    const auto saved = ds2::PlayerFit();
    ds2::SetPlayerFit({});
    for (const auto ride : {CameraPosture::Board, CameraPosture::Truck, CameraPosture::Rider}) {
        ds2::SteadyCamera camera;
        double now = 1, level = 0;
        const auto step = [&](const decima::ViewFrustum& view, CameraPosture posture, double elapsed) {
            now += elapsed;
            return camera.Follow(view, body, {}, 0, posture == CameraPosture::OnFoot, now, 7, posture).position[2];
        };
        for (int frame = 0; frame < 90; ++frame) {
            level = step(foot, CameraPosture::OnFoot, dt);
            if (level > 1.721) break;
        }
        Check(level > 1.721 && level < 1.75, "catch the first quiet adjustment before it finishes");
        Check(Near(step(foot, CameraPosture::OnFoot, .35), level, .001),
              "a gap on foot still preserves the unfinished standing adjustment");
        const double seat = ride == CameraPosture::Truck ? 1.013 : 1.56;
        const auto mounted = Camera(0, 0, seat, 0, 0);
        for (int frame = 0; frame < 135; ++frame) step(mounted, ride, dt);
        Check(Near(step(foot, CameraPosture::OnFoot, dt), standing, .001),
              "leaving a vehicle restores measured height without resuming the pre-ride blend");
    }
    ds2::SetPlayerFit(saved);
}

void TruckHeightAdjustmentIsLocal() {
    using ds2::CameraPosture;
    const auto saved = ds2::PlayerFit();
    auto fit = saved;
    fit.Set(core::FitKey::CameraHeight, 2);
    fit.Set(core::FitKey::TruckSeat, -4);
    fit.Set(core::FitKey::BoardHeight, 3);
    fit.Set(core::FitKey::MotorcycleSeat, -5);
    ds2::SetPlayerFit(fit);
    ds2::SteadyCamera steady;
    auto cab = Camera(0, 0, 1, 60.15f, 8);
    cab.position = {.0442, -.0154, 1.0001};
    const auto body = Body(0, 0, 0);
    const auto at = [&](double now, float y) {
        core::Pose head{};
        head.position.y = y;
        const auto v = steady.Follow(cab, body, head, 0, true, now, 7, CameraPosture::Truck);
        return decima::TrackHead(v, head)->position[2];
    };
    Check(Near(at(1, 0), .9601, .001) && ds2::LastHeight(1).truck, "a separate seat offset applies once in the cab");
    Check(Near(at(1.2, -.15f), .8101, .001), "the seat offset preserves subsequent head travel");
    Check(!ds2::LastHeight(1.9).truck, "an old sample cannot select seat controls on a later camera");
    auto standing = Camera(0, 0, 1.73, 0);
    const auto walk = steady.Follow(standing, body, {}, 0, true, 2, 7, CameraPosture::OnFoot);
    Check(Near(walk.position[2], 1.74, .001) && !ds2::LastHeight(2).truck, "leaving the cab restores the walking fit");
    for (int i = 1; i <= 70; ++i)
        steady.Follow(standing, body, {}, 0, true, 2 + i * kFrame, 7, CameraPosture::OnFoot);
    Check(ds2::LastHeight(4.1).standing_cm == 173, "the standing reference excludes both personal offsets");
    const auto board = steady.Follow(standing, body, {}, 0, true, 4.2, 7, CameraPosture::Board);
    Check(Near(board.position[2], 1.60, .001) && ds2::LastHeight(4.2).board, "seat adjustment does not affect the board");
    const auto motorcycle = steady.Follow(Camera(0, 0, 1.22, 0), body, {}, 0, true, 4.3, 7, CameraPosture::Rider);
    const auto ride = ds2::LastHeight(4.3);
    Check(ride.known && ride.Key() == core::FitKey::MotorcycleSeat && ride.Posture() == core::CalibrationPosture::Motorcycle,
          "a tracked motorcycle selects its own fit and recentering posture");
    Check(Near(motorcycle.position[2], 1.17, .001), "the motorcycle uses its own height offset");
    ds2::SetPlayerFit(saved);
}

void WalkingFitCannotChangeSavedTruckHeight() {
    using ds2::CameraPosture;
    const auto saved = ds2::PlayerFit();
    auto fit = *core::Fit::FromJson(R"({"camera_height_cm":2,"truck_seat_cm":-6})");
    fit.Set(core::FitKey::CameraHeight, 12);
    ds2::SetPlayerFit(fit);
    ds2::SteadyCamera steady;
    auto cab = Camera(0, 0, 1, 60.15f, 8);
    cab.position = {.0442, -.0154, 1.0001};
    const auto body = Body(0, 0, 0);
    const auto view = steady.Follow(cab, body, {}, 0, true, 1, 7, CameraPosture::Truck);
    Check(Near(view.position[2], .9601, .001), "editing walking height preserves the migrated truck height");
    const auto board = steady.Follow(Camera(0, 0, 1.73, 0), body, {}, 0, true, 1.1, 7, CameraPosture::Board);
    Check(Near(board.position[2], 1.59, .001), "editing walking height also preserves the migrated board height");
    ds2::SetPlayerFit(saved);
}

void TruckSeatKeepsItsOwnLevel() {
    using ds2::CameraPosture;
    const auto saved = ds2::PlayerFit();
    auto fit = *core::Fit::FromJson(R"({"camera_height_cm":2,"truck_seat_cm":0})");
    ds2::SetPlayerFit(fit);
    ds2::SteadyCamera steady;
    // Relative native seat, level shot on the instrumented truck. Driver camera is pitched down eight degrees.
    const auto body = Body(0, 0, 0);
    auto cab = Camera(0, 0, 1, 60.15f, 8);
    cab.position = {.0442, -.0154, 1.0001};
    const auto at = [&](double now, float physical) {
        core::Pose h{};
        h.position.y = physical;
        const auto v = steady.Follow(cab, body, h, 0, true, now, 7, CameraPosture::Truck);
        return decima::TrackHead(v, h)->position[2];
    };
    Check(Near(at(1, 0), 1.0201, .001), "truck seat height has the personal fit once, without a walking tilt correction");
    Check(!steady.crouched(1), "a truck does not report a stick crouch");
    Check(Near(at(1.03, -.55f), 1.0201, .001), "sitting down must not apply the seat descent twice");
    Check(Near(at(1.06, .04f), 1.0601, .001), "raising the head still raises the eyes in the cab");
    const auto ride = steady.Follow(Camera(0, 0, 1.64, 0), body, {}, 0, false, 1.09, 7, CameraPosture::Rider);
    Check(Near(ride.position[2], 1.74, .001), "switching out of a truck discards only the seat filter");
    const auto tall = steady.Follow(Camera(0, 0, 1.52, 0, 0), body, {}, 0, false, 1.12, 7, CameraPosture::Truck);
    Check(Near(tall.position[2], 1.54, .001), "a higher seat is still independent of the walking fit");
    const auto away = Camera(3, 0, 1.66, 0);
    Check(steady.Follow(away, body, {}, 0, false, 1.15, 7, CameraPosture::Truck).position == away.position,
          "a view away from the local body is still native");
    ds2::SetPlayerFit(saved);
}

// He gets on with the taller body of the walk, which comes down within half a second. Its part of the camera is not the seat's.
void TheSeatWaitsForTheBodyToComeDown() {
    using ds2::CameraPosture;
    for (const auto ride : {CameraPosture::Truck, CameraPosture::Rider, CameraPosture::Board}) {
        // 11 cm under the game's in the truck and 9 on the motorcycle, for a player who has set nothing.
        const double seat = ride == CameraPosture::Truck ? 1.09 : ride == CameraPosture::Rider ? 1.11 : 1.2;
        for (const bool follows : {true, false}) {  // whether the game's camera on the ride goes by the raised head
            ds2::SteadyCamera steady;
            double seen = 0;
            for (int i = 0; i <= 90; ++i) {
                const float raised = .2f * std::exp(-i / 90.f / .12f);
                const auto camera = Camera(0, 0, 1.2 + (follows ? raised : 0), 60, 0);
                seen = steady.Follow(camera, Body(0, 0, 0), {}, 0, true, 1 + i / 90., 7, ride, 0, raised).position[2];
            }
            Check(Near(seen, seat, .006), "the seat is where the game has it, not lower by the part of a body that is coming down");
        }
    }
}

void MissingBodyInvalidatesThePostureForCalibration() {
    using ds2::CameraPosture;
    ds2::SteadyCamera steady;
    const auto native = Camera(0, 0, 1.58, 0);
    steady.Follow(native, Body(0, 0, 0), {}, 0, true, 1, 7, CameraPosture::Board);
    Check(ds2::LastHeight(1).board, "a valid board body selects the independent calibration");
    steady.Follow(native, {}, {}, 0, true, 1.03, 7, CameraPosture::Board);
    Check(!ds2::LastHeight(1.03).board && !ds2::LastHeight(1.03).standing_cm,
          "a missing player body cannot leave a previous posture available to the panel");
}

void SeatOwnershipSurvivesNativeTilt() {
    using ds2::CameraPosture;
    ds2::SteadyCamera steady;
    const auto body = Body(0, 0, 0);
    const core::Pose head{{}, {0, -.12f, -.08f}};
    const auto sample = [&](float down, double at) {
        auto cab = Camera(0, 0, 1, 60.15f, down);
        cab.position = {.0442, -.0154, 1.0001};  // observed driver attachment
        return steady.Follow(cab, body, head, 0, true, at, 7, CameraPosture::Truck);
    };
    const auto neutral = sample(8, 1);
    for (const float down : {45.f, 60.f, 72.f}) {
        const auto pitched = sample(down, 1 + down * .001);
        Check(Near(neutral.position[0], pitched.position[0]) && Near(neutral.position[1], pitched.position[1]) &&
              Near(neutral.position[2], pitched.position[2]),
              "the driver camera keeps its fitted seat when only its native pitch changes");
    }
}

void LeanOverTheTruckControls() {
    using ds2::CameraPosture;
    const auto saved = ds2::PlayerFit();
    auto fit = *core::Fit::FromJson(R"({"camera_height_cm":2,"truck_seat_cm":0})");
    ds2::SetPlayerFit(fit);
    const auto body = Body(0, 0, 0);
    auto cab = Camera(0, 0, 1, 60.15f, 8);
    cab.position = {.0442, -.0154, 1.0001};
    for (const double hz : {30., 45., 90.}) {
        ds2::SteadyCamera steady;
        double now = 1;
        const auto at = [&](float head_y, std::uint64_t stream, std::uint64_t epoch = 0) {
            core::Pose h{};
            h.position = {.055f, head_y, -.14f};
            const auto v = steady.Follow(cab, body, h, 0, true, now += 1 / hz, stream, CameraPosture::Truck, epoch);
            Check(!steady.crouched(now), "a lean in the cab cannot confirm an on-foot crouch");
            return decima::TrackHead(v, h)->position[2];
        };
        for (const float entry : {0.f, -.55f}) {
            const std::uint64_t stream = entry == 0 ? 7 : 8;
            for (int i = 0; i < hz; ++i) at(entry, stream);
            const auto reference = at(entry, stream);
            Check(Near(reference, 1.0201, .001), "the truck applies the seat descent and the fit once at entry");
            for (const float dy : {-.10f, -.20f, -.30f, -.20f, -.10f, 0.f, .10f, 0.f}) {
                Check(Near(at(entry + dy, stream) - reference, dy, .001),
                      "leaning over the controls after sitting keeps every centimetre down and back up");
            }
        }
        Check(Near(at(0, 8, 1), 1.0201, .001), "recentering in the same cab and stream forgets the old seated offset");
        for (int i = 0; i < hz; ++i) at(-.55f, 9, 1);
        Check(Near(at(0, 10, 1), 1.0201, .001), "a new stream inherits no seated offset");
    }
    ds2::SetPlayerFit(saved);
}

void JumpFollowsTheBodyWithoutALandingDip() {
    ds2::SteadyCamera steady;
    constexpr double kRise = 0.38, kFlight = 0.60, kStep = 1.0 / 45;
    const auto height = [&](double at, double ground, bool jumping) {
        const auto posture = jumping ? ds2::CameraPosture::Jump : ds2::CameraPosture::OnFoot;
        return steady.Follow(Camera(0, 0, ground + 1.72, 0), Body(0, 0, ground), {}, 0, true, at, 7, posture)
            .position[2];
    };
    Check(Near(height(1, 0, false), 1.72), "stand above level ground before a jump");
    for (int i = 1; i <= 27; ++i) {
        const double t = i * kStep;
        const double ground = kRise * std::sin(std::numbers::pi * t / kFlight);
        Check(Near(height(1 + t, ground, true), ground + 1.72), "the eyes follow the body's vertical travel during a jump");
    }
    for (int i = 28; i <= 72; ++i)
        Check(height(1 + i * kStep, 0, false) >= 1.719, "landing must not leave the eyes below their standing height");
}

void ShortBendKeepsItsTravelWhileTheBodyFinishesStanding() {
    ds2::SteadyCamera still, bending;
    const auto follow = [](ds2::SteadyCamera& steady, double now, double eyes, float head_height) {
        core::Pose head{};
        head.position.y = head_height;
        const auto neutral = steady.Follow(Camera(0, 0, eyes, 0), Body(0, 0, 0), head, 0, true, now, 7,
                                           ds2::CameraPosture::OnFoot);
        return decima::TrackHead(neutral, head)->position[2];
    };
    double now = 1;
    for (int i = 0; i < 60; ++i) {
        now += kFrame;
        follow(still, now, 1.32, 0);
        follow(bending, now, 1.32, 0);
    }
    double height = 0;
    do {
        now += kFrame;
        height = follow(still, now, 1.72, 0);
        follow(bending, now, 1.72, 0);
    } while (still.crouched(now).value_or(false) && now < 4);
    Check(still.crouched(now) == std::optional(false) && height < 1.60, "the camera is still low while the animation is standing up");
    now += kFrame;
    const auto rest = follow(still, now, 1.72, 0);
    const auto down = follow(bending, now, 1.72, -.12f);
    Check(Near(rest - down, 0.12, 0.005), "a shallow bend after standing up gives the head its full travel");
    for (int i = 0; i < 90; ++i) follow(bending, now += kFrame, 1.72, -.40f);
    for (int i = 0; i < 90; ++i) height = follow(bending, now += kFrame, 1.32, -.40f);
    Check(Near(height, 1.32, 0.02), "the acknowledged physical crouch still shares one descent with the game");
}

void LeanOverCargoAfterCrouching() {
    using ds2::CameraPosture;
    const auto body = Body(0, 0, 0);
    for (const double hz : {30., 45., 90.}) {
        for (const float entry : {0.f, -.4f}) {
            ds2::SteadyCamera steady;
            double now = 1;
            const auto at = [&](double eyes, float dy) {
                auto head = Head(20, -40);
                head.position = {.05f, dy, -.23f};
                const auto v = steady.Follow(Camera(0, 0, eyes, 0, 40), body, head, 0, true, now += 1 / hz,
                                             7, CameraPosture::OnFoot);
                return decima::TrackHead(v, head)->position[2];
            };
            for (int i = 0; i < hz; ++i) at(1.72, 0);
            for (int i = 0; i < hz / 3; ++i) at(1.72, entry);
            for (int i = 0; i < hz * 3; ++i) at(1.20, entry);
            const double reference = at(1.20, entry);
            Check(Near(reference, 1.20, .02), "the physical bend and the crouching animation share one descent");
            for (const float dy : {-.10f, -.20f, -.30f, -.20f, -.10f, 0.f, .10f, 0.f}) {
                Check(Near(at(1.20, entry + dy) - reference, dy, .002), entry == 0 ?
                    "a stick crouch keeps the extra lean towards the cargo" :
                    "a settled physical crouch keeps the extra lean towards the cargo");
                Check(steady.crouched(now) == true, "a lean over a crouch does not change its native status");
            }
            const auto released = at(1.20, 0);
            Check(Near(released, entry == 0 ? reference : 1.72, .002),
                  "straightening the neck raises only a crouch that followed the head");
            for (int i = 0; i < hz * 3; ++i) at(1.72, 0);
            Check(Near(at(1.72, -.1f), 1.62, .002), "a later standing bend has no crouch offset");
        }
    }
}


#include "steady_camera_bend.inl"
#include "steady_camera_room.inl"

void SlowCrouchKeepsSharingTheDescent() {
    for (const int hz : {30, 45, 90}) {
        ds2::SteadyCamera steady;
        double now = 1;
        const auto at = [&](double game, float y) {
            core::Pose head{};
            head.position.y = y;
            const auto v = steady.Follow(Camera(0, 0, game, 0, 0), Body(0, 0, 0), head, 0, true, now += 1.0 / hz,
                                         7, ds2::CameraPosture::OnFoot);
            return decima::TrackHead(v, head)->position[2];
        };
        at(1.72, 0);
        at(1.72, -.27f);
        for (int i = 0; i < hz * 2; ++i) at(1.20, -.27f - .09f * static_cast<float>(i) / hz);
        for (int i = 0; i < hz; ++i) at(1.20, -.45f);
        const double low = at(1.20, -.45f);
        Check(Near(low, 1.20, .02), "a continuous slow crouch is one descent even at small distances per frame");
        Check(Near(at(1.20, -.55f), low - .10, .002), "a new reach after that slow crouch has its full travel");
    }
}

void BriefTrackingGapDuringALean() {
    using ds2::CameraPosture;
    for (const auto posture : {CameraPosture::Truck, CameraPosture::OnFoot}) {
        const bool cab = posture == CameraPosture::Truck;
        const auto game = Camera(0, 0, cab ? 1.0 : 1.28, 0, 0);
        const float entry = cab ? -.55f : 0;
        for (const double gap : {.16, .26, .49}) {
            ds2::SteadyCamera steady;
            const auto at = [&](double now, float y, std::uint64_t stream) {
                core::Pose head{};
                head.position.y = y;
                const auto v = steady.Follow(game, Body(0, 0, 0), head, 0, true, now, stream, posture, 3);
                return decima::TrackHead(v, head)->position[2];
            };
            for (int i = 0; i < 50; ++i) at(1 + i * .02, entry, 7);
            const double height = at(2, entry - .20f, 7);
            Check(Near(at(2 + gap, entry - .20f, 7), height), "a slow frame keeps the reference of the lean");
            // At the start of the return the packet has expired but its delta has not yet changed.
            Check(Near(at(2 + gap + .15, entry - .20f, 0), height), "the fade begins without a jump in the origin");
            Check(Near(at(2 + 2 * gap, entry - .20f, 7), height), "a brief missing sample does not become a new seat or crouch");
            Check(Near(at(2 + 2 * gap + .02, entry, 7), height + .2), "the eyes can come back after tracking recovers");
            at(2 + 2 * gap + .2, 0, 0);
            Check(Near(at(2 + 2 * gap + .6, 0, 7), height + .2), "a stale reference is not reused after tracking expires");
        }
    }
}

void BoardEyesStayWithTheRider() {
    using ds2::CameraPosture;
    const auto saved = ds2::PlayerFit();
    auto fit = *core::Fit::FromJson(R"({"camera_height_cm":2,"truck_seat_cm":0})");
    ds2::SetPlayerFit(fit);
    // Parked at 55 degrees in S071/084. Shoulder positions are in the tilted model frame.
    const core::Vec3 up{-.27141f, .00063f, .96246f}, forward{.92227f, .28614f, .25988f};
    const decima::BodyFrame rider{{}, core::Cross(forward, up), forward, up};
    const core::Vec3 middle{.06776f, .21610f, 1.14756f};
    const double shoulder = core::Dot(middle, rider.Direction({0, 0, 1}));
    auto board = Camera(0, 0, 1.63, 0, 8);
    board.position = {.1189, -.0332, 1.6049};
    board.axis_forward = {.97135f, .19354f, -.13791f};
    board.axis_up = {.13992f, .00334f, .99016f};
    const auto standing = Camera(0, 0, 1.79, 0, 0);
    const auto flat = Body(0, 0, 0);
    ds2::SteadyCamera steady;
    double now = 1;
    const auto foot = [&] {
        return steady.Follow(standing, flat, {}, 0, true, now += kFrame, 7, CameraPosture::OnFoot).position[2];
    };
    for (int i = 0; i < 100; ++i) foot();
    const double learned = foot();
    for (std::uint64_t epoch : {1, 2, 3}) {
        const auto at = [&](float y, double native_drop = 0) {
            auto head = Head(0, -55);
            head.position.y = y;
            auto native = board;
            native.position[2] -= native_drop;
            const auto v = steady.Follow(native, rider, head, 0, false, now += kFrame, 7, CameraPosture::Board, epoch);
            return decima::TrackHead(v, head)->position[2];
        };
        for (int i = 0; i < 60; ++i) at(0);
        const double level = at(0);
        Check(Near(level - .02 - shoulder, .41, .02), "the board's eyes come down to the rider's hand reference");
        Check(!steady.crouched(now), "a low riding posture cannot report an on-foot crouch");
        Check(Near(at(-.10f), level - .10) && Near(at(.06f), level + .06), "the board preserves physical head travel in both directions");
        // S018/041: 29 cm of room movement and 27 cm of extra descent in the neutral view.
        for (int i = 0; i < 36; ++i) at(-.29f, .329);
        Check(Near(at(-.29f, .329), level - .29, .012), "the board counts the headset descent once");
        Check(Near(at(0, .329), level, .012), "the board returns with the headset while the native view is still low");
        for (int i = 0; i < 140; ++i) at(0, .14);
        Check(at(0, .14) < level - .06, "the board keeps a sustained native dip with the headset neutral");
        const auto ride = steady.Follow(Camera(0, 0, 1.64, 0), flat, {}, 0, false, now += kFrame, 7, CameraPosture::Rider);
        Check(Near(ride.position[2], 1.74), "a wheeled rider never inherits the board's height");
        at(0);
        Check(Near(foot(), learned, .002), "dismounting restores the learned walking height without accumulating a fit");
    }
    ds2::SetPlayerFit(saved);
}

void OneLens() {
    const auto first = Camera(0, 0, 1.72, 0);
    auto down = first;
    for (float* edge : {&down.top, &down.bottom, &down.left, &down.right}) *edge *= 0.9f;
    Check(ds2::KeepLens(down, first) && down == first, "a lens that the tilt made narrower goes back to the first");
    for (const auto change : {+[](decima::ViewFrustum& view) { view.right *= 0.9f; },
                              +[](decima::ViewFrustum& view) { view.top *= 0.9f; },
                              +[](decima::ViewFrustum& view) { view.near_plane = 0.1f; },
                              +[](decima::ViewFrustum& view) { view.far_plane = 10; },
                              +[](decima::ViewFrustum& view) { view.projection_mode = 1; },
                              +[](decima::ViewFrustum& view) { for (float* edge : {&view.top, &view.bottom, &view.left, &view.right}) *edge *= 0.5f; }}) {
        auto other = first;
        change(other);
        const auto before = other;
        Check(!ds2::KeepLens(other, first) && other == before, "another kind of lens is another camera");
    }
}

}  // namespace

int main() {
    OverTheBody();
    TheHeadTurnsTheGame();
    SlowFrames();
    TheHeadCrouchesInTheRoom();
    TheRoomStaysWhereItWas();
    StandWithTheHead();
    TheFitMovesTheEyes();
    TheFitSetsHowDeepTheHeadGoes();
    TheEyesStandOverTheBody();
    BesideTheNativeStandingHeight();
    AStandingReferenceDoesNotLiftTheRider();
    ASeatEndsOnlyThePendingHeightBlend();
    RestReturnsToEyesWithoutReportingACrouch();
    WalkingFitCannotChangeSavedTruckHeight();
    TruckSeatKeepsItsOwnLevel();
    TheSeatWaitsForTheBodyToComeDown();
    TruckHeightAdjustmentIsLocal();
    MissingBodyInvalidatesThePostureForCalibration();
    SeatOwnershipSurvivesNativeTilt();
    LeanOverTheTruckControls();
    JumpFollowsTheBodyWithoutALandingDip();
    ShortBendKeepsItsTravelWhileTheBodyFinishesStanding();
    LeanOverCargoAfterCrouching();
    AClippedFootCameraSharesThePhysicalDescent();
    SlowCrouchKeepsSharingTheDescent();
    BriefTrackingGapDuringALean();
    BoardEyesStayWithTheRider();
    OneLens();
}
