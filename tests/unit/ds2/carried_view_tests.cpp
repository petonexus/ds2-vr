// The neutral view on the board and in the cab: it faces their front, turns with them, and none of the game's own camera
// reaches it.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numbers>
#include <optional>

#include "decima/camera_look.h"
#include "decima/head_view.h"
#include "ds2/cab_lever.h"
#include "ds2/direction_check.h"
#include "ds2/player_fit.h"
#include "ds2/steady_camera.h"

namespace {

using ds2::CameraPosture;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "carried view: %s\n", why);
    std::exit(1);
}

constexpr float Radians(float degrees) { return degrees * std::numbers::pi_v<float> / 180; }
float Wrapped(float degrees) { return std::remainder(degrees, 360.f); }
bool Near(double a, double b, double within) { return std::abs(a - b) < within; }
bool Same(float a, float b, float within = .1f) { return std::abs(Wrapped(a - b)) < within; }
float Left(const std::array<float, 3>& axis) { return std::atan2(-axis[0], axis[1]) * 57.29578f; }

// Degrees: to the left of +Y, up, and over to the right.
decima::BodyFrame Body(float left, float up = 0, float over = 0, std::array<double, 3> at = {}) {
    const auto turn = [&](core::Vec3 v) {
        return core::Rotate({0, 0, std::sin(Radians(left) / 2), std::cos(Radians(left) / 2)},
                            core::Rotate({std::sin(Radians(up) / 2), 0, 0, std::cos(Radians(up) / 2)},
                                         core::Rotate({0, std::sin(Radians(over) / 2), 0, std::cos(Radians(over) / 2)}, v)));
    };
    return {at, turn({1, 0, 0}), turn({0, 1, 0}), turn({0, 0, 1})};
}

std::array<double, 3> At(const decima::BodyFrame& body, core::Vec3 local) {
    const auto world = body.right * local.x + body.forward * local.y + body.up * local.z;
    return {body.position[0] + world.x, body.position[1] + world.y, body.position[2] + world.z};
}

core::Pose Head(float left) { return {{0, std::sin(Radians(left) / 2), 0, std::cos(Radians(left) / 2)}, {}}; }

struct Player {
    ds2::SteadyCamera steady;
    double now = 1, frame = 1. / 45;
    float native = 0, stick = 0, head = 0, seen = 0;
    core::Vec3 camera{0, 0, 1};  // the game's own, over the body and in its axes
    float raised = 0;            // how far the mod holds it up
    std::uint64_t stream = 7, room = 0;
    decima::ViewFrustum view{};

    float Step(CameraPosture posture, const std::optional<decima::BodyFrame>& body, bool steered = false, double seconds = 0) {
        decima::ViewFrustum game{};
        if (body) game.position = At(*body, camera);
        game.axis_forward = {-std::sin(Radians(native)), std::cos(Radians(native)), 0};
        game.axis_right = {std::cos(Radians(native)), std::sin(Radians(native)), 0};
        game.axis_up = {0, 0, 1};
        view = steady.Follow(game, body, Head(head), stick, steered, now += seconds > 0 ? seconds : frame, stream, posture, room, raised);
        seen = Left(view.axis_forward);
        return seen;
    }
    // The biggest turn between two frames that the player did not ask for.
    float Go(CameraPosture posture, const std::optional<decima::BodyFrame>& body, double seconds, bool steered = false) {
        float most = 0;
        for (double end = now + seconds; now < end;) {
            const float before = seen;
            most = std::max(most, std::abs(Wrapped(Step(posture, body, steered) - before)));
        }
        return most;
    }
    void Walk(float look, double seconds = 1) {
        native = look;
        camera = {0, 0, 1.72f};
        Go(CameraPosture::OnFoot, Body(look), seconds, true);
        Check(Same(seen, look), "the walk starts where the player looks");
    }
};

// S049: the board stood at -73, and the game's camera on it at 129 whatever the view. In 005 the view came on
// board at -142, across it, and in 001 along it.
constexpr float kBoard = -73, kNative = 129, kAcross = -142;

void TheBoardIsAheadOnceThePlayerIsOnIt() {
    for (const double hz : {30., 45., 72., 90., 120.}) {
        // From either side, with the back to it, and along it.
        for (const float look : {kAcross, kBoard + 69, kBoard + 175, kBoard - 175, kBoard}) {
            for (const float head : {0.f, 60.f, -50.f}) {
                Player player;
                player.frame = 1 / hz;
                player.Walk(look);
                player.head = head;
                player.Go(CameraPosture::Unspecified, Body(kBoard), 2.3);  // the mount, up to the drive
                Check(Same(player.seen, look), "nothing turns the view while the player gets on");
                player.native = kNative;
                player.camera = {0, 0, 1.56f};
                const float most = player.Go(CameraPosture::Board, Body(kBoard), 2.6);
                Check(Same(player.seen, kBoard), "on the board the view faces the front of the board");
                Check(static_cast<double>(most) <= 121 / hz + .01, "and it gets there without a jump");
                const auto tracked = decima::TrackHead(player.view, Head(head));
                Check(tracked && Same(Left(tracked->axis_forward), kBoard + head), "the player's own head stays free of it");
            }
        }
    }
}

void TheViewTurnsWithTheBoardAndNotWithTheGamesCamera() {
    Player player;
    player.Walk(kBoard);
    player.camera = {0, 0, 1.56f};
    player.Go(CameraPosture::Board, Body(kBoard), 1);
    for (int i = 0; i < 300; ++i) {
        // Backwards and forwards, up and down a slope, over on its side in the bends. The rider's camera swings by itself.
        const float at = kBoard + 100 * std::sin(.02f * static_cast<float>(i));
        player.native = kNative + 40 * std::sin(.3f * static_cast<float>(i));
        const auto board = Body(at, 25 * std::sin(.05f * static_cast<float>(i)), 20 * std::sin(.07f * static_cast<float>(i)),
                                {-.1 * i, .05 * i, 0});
        Check(Same(player.Step(CameraPosture::Board, board), Left({board.forward.x, board.forward.y, 0})),
              "the view turns with the board, frame by frame, and with nothing else");
    }
    // Parked across a slope in S071/084, where the game's camera stood 6 degrees aside of it.
    const core::Vec3 up{-.27141f, .00063f, .96246f}, forward{.92227f, .28614f, .25988f};
    player.Go(CameraPosture::Board, decima::BodyFrame{{}, core::Cross(forward, up), forward, up}, 2);
    Check(Same(player.seen, -72.8f), "a tilted board still points where it points");
}

// The game's camera hangs on the rider's head, which a bend takes aside. In S046/037 the eyes went over to it at 15 cm
// and stood 40 cm higher from one sample to the next.
void ABendOnTheBoardLeavesTheEyesOverIt() {
    Player player;
    player.Walk(kBoard);
    const auto body = Body(kBoard);
    player.Go(CameraPosture::Board, body, 2);
    const auto rest = player.view.position;
    Check(Near(rest[2], 1.57, .01), "straight on the eyes are as high as they may be on the board");
    for (const core::Vec3 bend : {core::Vec3{.3f, .1f, 1.95f}, core::Vec3{-.5f, 0, 1.1f}, core::Vec3{.16f, 0, 1.72f}, core::Vec3{0, 0, 1.72f}}) {
        player.camera = bend;
        for (int i = 0; i < 40; ++i) {
            player.Step(CameraPosture::Board, body);
            for (std::size_t axis = 0; axis < 3; ++axis)
                Check(Near(player.view.position[axis], rest[axis], .01), "a bend moves the rider's head, not the eyes");
        }
    }
    player.camera = {0, -2.6f, 1.9f};
    player.Step(CameraPosture::Board, body);
    Check(Near(player.view.position[2], 1.9, .001), "a camera behind him is another view, and the eyes are not held in it");
}

// S047 / 004 at 576607159: the board climbs in a bend, and the rider is held up under his eyes by 0 to 45 cm. Between one
// frame and the next the eyes went 13 cm down to where they rest over the board.
void ABendOnRisingGroundDoesNotJoltTheEyes() {
    for (const double frame : {1. / 90, 1. / 45, .03}) {
        Player player;
        player.frame = frame;
        player.Walk(kBoard);
        auto body = Body(kBoard);
        player.raised = .36f;  // the taller body of the walk
        player.Go(CameraPosture::Board, body, .1);
        player.raised = 0;
        player.Go(CameraPosture::Board, body, 2);
        double over = player.view.position[2] - body.position[2], ground = body.position[2];
        const double rests = over;
        for (double t = 0; t < 6; t += frame) {
            player.raised = std::max(0.f, .30f * static_cast<float>(std::sin(3 * t)));
            player.camera = {0, 0, 1.68f + player.raised};
            body.position[2] = ground + (t < 2 ? 1.2 * t : t < 4 ? 2.4 - .9 * (t - 2) : .6);
            const double before = over;
            player.Step(CameraPosture::Board, body);
            over = player.view.position[2] - body.position[2];
            Check(std::abs(over - before) < 2.2 * frame + .003, "the eyes leave their place over the board no faster than the ground turns");
            Check(std::abs(over - rests) < .085, "and never go far from it");
        }
    }
}

void TheStickTurnsTheViewOnTheBoard() {
    for (const bool smooth : {false, true}) {
        Player player;
        player.stick = -30;  // turned on foot before
        player.Walk(kBoard);
        player.native = kNative;
        player.camera = {0, 0, 1.56f};
        player.Go(CameraPosture::Board, Body(kBoard), 1);
        const float before = player.stick;
        for (int i = 1; i <= (smooth ? 90 : 3); ++i) {
            player.stick = before + (smooth ? 1.5f : 45.f) * static_cast<float>(i);
            Check(Same(player.Step(CameraPosture::Board, Body(kBoard)), kBoard - (player.stick - before)),
                  "each step of the stick turns the view at once and in full");
        }
        // 001: three snaps to the right, and the view stood at 152.
        player.Go(CameraPosture::Board, Body(kBoard), 5);
        Check(Same(player.seen, 152), "the board does not pull the view back to its front");

        // The road: a hitch of the camera, one long enough to be a gap, and two frames that did not know the board.
        player.Step(CameraPosture::Board, Body(kBoard + 4), false, .15);
        player.Step(CameraPosture::Board, Body(kBoard + 10), false, .4);
        Check(Same(player.seen, 162), "a hitch keeps the view where it was on the board");
        player.stick += 20;
        Check(Same(player.Step(CameraPosture::Board, Body(kBoard + 10), false, .4), 142), "and a turn made during one arrives");
        player.stick -= 20;
        player.Step(CameraPosture::Board, Body(kBoard + 10));
        player.Go(CameraPosture::Unspecified, Body(kBoard + 10), .05);
        player.Go(CameraPosture::Board, Body(kBoard + 10), 2);
        Check(Same(player.seen, 162), "the same ride never turns the player to the front twice");

        // The player recentres with the head at 40 to the left: the view faces the same way on the board as before.
        player.head = 40;
        player.Step(CameraPosture::Board, Body(kBoard + 10));
        player.head = 0, ++player.room;
        player.Go(CameraPosture::Board, Body(kBoard + 10), 1);
        Check(Same(player.seen, 162), "a recentre does not turn the neutral view on the board");

        // The headset loses its head for a second.
        player.stream = 0;
        Check(player.Go(CameraPosture::Board, Body(kBoard + 10), 1) < .1f && Same(player.seen, 162), "a lost head turns nothing");
        player.stream = 7;

        // A menu, and then a session of the headset that counts the turns of the stick anew.
        player.Step(CameraPosture::Board, Body(kBoard + 10), false, 6);
        Check(Same(player.seen, 162), "the view is where it was after a menu");
        player.stream = 8, player.stick = 0;
        player.Step(CameraPosture::Board, Body(kBoard + 10), false, 6);
        Check(Same(player.seen, 162), "and after a new session of the headset");
        // Another save, on a board that stands elsewhere.
        player.Step(CameraPosture::Board, Body(50, 0, 0, {900, 20, 3}), false, 20);
        Check(Same(player.seen, 50 - 135), "a loaded ride keeps the player's side of the board");
    }
}

void GettingOffLeavesNothingBehind() {
    for (const double hz : {30., 90.}) {
        Player player;
        player.frame = 1 / hz;
        player.Walk(20);
        for (const float board : {kBoard, 160.f, -20.f}) {
            player.camera = {0, 0, 1.56f};
            player.native = kNative;
            const float mount = player.Go(CameraPosture::Board, Body(board), 2.5);
            Check(static_cast<double>(mount) <= 121 / hz + .01 && Same(player.seen, board), "every ride starts at its own front");
            // It goes on, turning, without the player.
            float at = board;
            for (int i = 0; i < 20; ++i) player.Step(CameraPosture::Board, Body(at += 1));
            const float off = player.seen;
            Check(Same(off, at), "the view turned with the board");
            Check(player.Go(CameraPosture::Unspecified, Body(at), .9) < .01f, "nothing jumps as the player steps off");
            player.camera = {0, 0, 1.72f};
            Check(player.Go(CameraPosture::OnFoot, Body(at + 70), 1.5, true) < .01f && Same(player.seen, off),
                  "on foot the view stays, wherever the body and the board turn");
        }
        // Off again before the view has come round, and at once on it again.
        player.Go(CameraPosture::Board, Body(player.seen + 150), .3);
        const float half = player.seen;
        Check(player.Go(CameraPosture::OnFoot, Body(0), .8, true) < .01f && Same(player.seen, half), "a turn that was cut short is over");
        player.Go(CameraPosture::Board, Body(0), 2.5);
        Check(Same(player.seen, 0), "and the next ride has its own");
    }
}

void OddFramesOfARide() {
    Player player;
    player.Walk(kBoard);
    player.camera = {0, 0, 1.56f};
    player.Go(CameraPosture::Board, Body(kBoard), 1);
    // On its nose the body points nowhere. It comes down the other way round.
    for (int i = 0; i < 20; ++i)
        Check(Same(player.Step(CameraPosture::Board, Body(kBoard, i % 2 ? 87.f : 93.f)), kBoard), "a board on its nose turns nobody");
    Check(player.Go(CameraPosture::Board, Body(kBoard + 180), 2.5) < 3 && Same(player.seen, kBoard + 180),
          "a board that comes down the other way round takes the view along without a jump");
    // The game puts the board somewhere else between two frames.
    Check(player.Go(CameraPosture::Board, Body(0, 0, 0, {40, 0, 0}), 2.5) < 3 && Same(player.seen, 0), "and so does a board that is moved");
    player.Step(CameraPosture::Board, {});
    Check(Same(player.seen, 0) && Same(player.Step(CameraPosture::Board, Body(1)), 1), "a frame without a body turns nothing");
    // The first frame of all is on the board: a save that loads there.
    Player loaded;
    loaded.native = kNative;
    loaded.head = 35;
    loaded.camera = {0, 0, 1.56f};
    Check(Same(loaded.Step(CameraPosture::Board, Body(kBoard)), kBoard), "a save on the board starts at its front, wherever the head is");
    // The headset starts a new session, which counts the turns of the stick anew, and the first frame of it is the ride's first.
    Player back;
    back.stick = -90;
    back.Walk(20);
    back.stream = 8, back.stick = 0, back.camera = {0, 0, 1.56f};
    Check(Same(back.Step(CameraPosture::Board, Body(kBoard), false, 6), kBoard), "turns of the stick out of sight do not set the ride aside");
    // A slow frame while the view still turns, or as the ride starts. The player sees the picture before and after it.
    for (const double hitch : {.2, .3, .45}) {
        for (const double into : {0., .1}) {
            Player slow;
            slow.Walk(kAcross);
            slow.camera = {0, 0, 1.56f};
            if (into > 0) slow.Go(CameraPosture::Board, Body(kBoard), into);
            const float before = slow.seen;
            Check(std::abs(Wrapped(slow.Step(CameraPosture::Board, Body(kBoard), false, hitch) - before)) < 6.1f, "a slow frame is no jump either");
            slow.Go(CameraPosture::Board, Body(kBoard), 2);
            Check(Same(slow.seen, kBoard), "and the turn still ends at the front");
        }
    }
    // A menu that opens while the view still turns.
    Player menu;
    menu.Walk(kAcross);
    menu.camera = {0, 0, 1.56f};
    menu.Go(CameraPosture::Board, Body(kBoard), .2);
    menu.Step(CameraPosture::Board, Body(kBoard), false, 4);
    Check(Same(menu.seen, kBoard), "the turn is over when the picture comes back");
}

// The game's walking camera: its base with the look on top, as 0xF1EF10 has it.
struct Walk {
    std::array<std::byte, 0x1000> mode{};
    ds2::LookBase measured;

    void Leave(float yaw, float slope, std::uint32_t id) {
        const auto base = core::Multiply({0, 0, std::sin(Radians(yaw) / 2), std::cos(Radians(yaw) / 2)},
                                         {std::sin(Radians(slope) / 2), 0, 0, std::cos(Radians(slope) / 2)});
        std::memcpy(mode.data() + 0x9F0, &base, sizeof base);
        std::memcpy(mode.data() + 0xA10, &id, sizeof id);
        measured.Arm();
    }
    // One frame, as steering.cpp does it. Gives where the game goes.
    float Step(const decima::ViewFrustum& view, const core::Pose& head) {
        auto look = ds2::LookOf(view, head);
        look.heading = std::remainder(look.heading - measured.base(), 6.2831853f);
        decima::WriteLook(mode.data(), look);
        core::Quat base;
        decima::CameraLook kept;
        std::memcpy(&base, mode.data() + 0x9F0, sizeof base);
        std::memcpy(&kept, mode.data() + 0xF90, sizeof kept);
        const float level = std::cos(kept.pitch);
        const auto ahead = core::Rotate(base, {-level * std::sin(kept.heading), level * std::cos(kept.heading), std::sin(kept.pitch)});
        const float camera = std::atan2(-ahead.x, ahead.y);
        measured.Follow(camera, look.heading);
        return camera * 57.29578f;
    }
};

// S049, 001 and 005: rides at -73, and walks 74 and 75 degrees aside of the view for as long as they lasted.
void TheFirstStepOffTheBoardGoesWhereThePlayerLooks() {
    constexpr std::uint32_t kVehicle = 0x2040BD48;
    for (const float side : {1.f, -1.f}) {
        for (const float slope : {0.f, 16.f, -16.f}) {
            for (const float head : {0.f, 55.f}) {
                Player player;
                Walk game;
                player.Walk(kAcross);
                float at = kBoard;
                for (int ride = 0; ride < 3; ++ride, at += 80 * side) {
                    player.camera = {0, 0, 1.56f};
                    player.native = kNative;
                    player.Go(CameraPosture::Board, Body(at, slope), 2.5);
                    for (int i = 0; i < 40; ++i) player.Step(CameraPosture::Board, Body(at += side, slope));
                    game.Leave(at, slope, kVehicle);
                    player.camera = {0, 0, 1.72f};
                    player.head = head;
                    for (int i = 0; i < 60; ++i) {
                        player.stick += i > 30 ? 3.f : 0;
                        const float look = player.Step(CameraPosture::OnFoot, Body(0), true) + head;
                        player.native = game.Step(player.view, Head(head));
                        Check(Same(player.native, look, .2f), "the first step and every other go where the player looks");
                    }
                    player.head = 0;
                }
            }
        }
    }
    // Were the angle somewhere the mod does not read it, the walk would still come round, twelve frames late.
    Player player;
    Walk game;
    player.Walk(83);
    game.Leave(-75, 0, 1);
    float first = 0, last = 0;
    for (int i = 0; i < 14; ++i) {
        const float look = player.Step(CameraPosture::OnFoot, Body(0), true);
        last = Wrapped(game.Step(player.view, {}) - look);
        if (!i) first = last;
    }
    Check(Same(first, -75) && Same(last, 0), "the walk he had for good is over within fourteen frames");
}

double Apart(const std::array<double, 3>& a, const std::array<double, 3>& b) {
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

// A point as the player sees it from the neutral eyes: to the right, ahead and up.
core::Vec3 Seen(const decima::ViewFrustum& view, const std::array<double, 3>& point) {
    const auto axis = [](const std::array<float, 3>& a) { return core::Vec3{a[0], a[1], a[2]}; };
    return decima::BodyFrame{view.position, axis(view.axis_right), axis(view.axis_forward), axis(view.axis_up)}.Point(point);
}

// S042/024, parked, in the axes of the truck: the driver's root and the joint of the lever, with the lever let go
// and pushed to the right. The cab leans 1.8 degrees over its wheels, and both lean with it.
void TheSeatLeansWithTheCab() {
    const auto cab = [](core::Vec3 up, core::Vec3 forward, std::array<double, 3> root) {
        return decima::BodyFrame{root, core::Cross(forward, up), forward, up};
    };
    const auto level = cab({.0029f, -.0012f, 1}, {.0001f, 1, .0012f}, {.4042, 1.5654, 2.3615});
    const auto leaning = cab({.0348f, -.0024f, .9994f}, {.0001f, 1, .0024f}, {.4477, 1.5621, 2.3495});
    const std::array lever{.6896, 1.8613, 2.5129}, lever_leaning{.7457, 1.8602, 2.4918};
    Player player;
    player.camera = {.051f, -.049f, .997f};
    const auto from_eyes = [&](const decima::BodyFrame& driver, const std::array<double, 3>& joint) {
        player.Step(CameraPosture::Truck, driver);
        return Seen(player.view, joint);
    };
    const auto rest = from_eyes(level, lever), pushed = from_eyes(leaning, lever_leaning);
    Check(core::Length(pushed - rest) < .01f, "the lever stays where it was before the eyes as the cab leans");
}

// The driver's trunk grows under the eyes a second after he sits, and the game's camera goes up with his head, more than half as fast
// again while it sways. The eyes learnt their seat before that, with what was left of the walk taken off.
void ATrunkThatGrowsLeavesTheEyesInTheSeat() {
    Player player;
    player.Walk(0);
    const auto cab = Body(0);
    std::optional<double> eyes;
    for (double t = 0; t < 4; t += player.frame) {
        player.raised = t < .4 ? static_cast<float>(.10 - .25 * t) : t < 1 ? 0.f : static_cast<float>(std::min(.14, .5 * (t - 1)));
        player.camera = {0, 0, 1.0f + player.raised * (t < 1 ? 1.f : 1.5f)};
        player.Step(CameraPosture::Truck, cab);
        if (t < .5) continue;
        if (!eyes) eyes = player.view.position[2];
        Check(std::abs(player.view.position[2] - *eyes) < .001, "his own trunk does not lift the eyes in the cab");
    }
}

// On acceleration and steep grades, keep the view fixed to the cab so that the lever stays within reach.
void GasDoesNotTakeTheLeverAway() {
    const auto saved = ds2::PlayerFit();
    for (const float fit_cm : {0.f, 20.f}) {
        auto fit = core::Fit{};
        fit.Set(core::FitKey::TruckSeat, fit_cm);
        ds2::SetPlayerFit(fit);
        for (const double hz : {30., 45., 60., 90., 120.}) {
            Player player;
            player.frame = 1 / hz;
            player.native = 60;
            player.camera = {.045f, -.05f, .997f};
            const auto parked = Body(60);
            player.Go(CameraPosture::Truck, parked, 1);
            const auto seat = parked.Point(player.view.position);
            Check(Near(static_cast<double>(seat.x), 0, .001) && Near(static_cast<double>(seat.y), 0, .001) &&
                  Near(static_cast<double>(seat.z), .997 + static_cast<double>(fit_cm) / 100, .001), "in a level cab the eyes are over the seat, as high as they were");
            const auto rest = Seen(player.view, At(parked, decima::kCapFromDriver));
            for (const bool hills : {false, true}) {
                double speed = 0, gone = 0;
                float off = 0;
                player.Go(CameraPosture::Truck, parked, .5);
                for (int i = 0; i < 9 * static_cast<int>(hz); ++i) {
                    const double t = i / hz;
                    const float at = static_cast<float>(t);
                    // Five seconds of gas, the brakes, and back in reverse. The cab squats, dives, and shakes over the ground.
                    const double pull = t < 5 ? 2.1 : speed > -3.8 ? -5 : 0;
                    speed += pull / hz, gone += speed / hz;
                    const float bump = 1.5f * std::sin(9 * at) + .8f * std::sin(47 * at);
                    const float squat = pull > 0 ? 9.f : pull < 0 ? -9.f : 0;
                    const float climb = hills ? 14 * std::sin(1.1f * at) : 0, side = hills ? 11 * std::sin(.7f * at) : 0;
                    const float road = 60 + 25 * std::sin(.4f * at);
                    const auto wheels = Body(road, climb, side, {-gone * std::sin(Radians(60)), gone * std::cos(Radians(60)), .03 * std::sin(47 * t)});
                    auto cab = Body(road, climb + squat + bump, side + .7f * bump);
                    cab.position = At(wheels, cab.up * 1.4f);
                    // What the game's camera does with the speed: behind, below, late in the bends, and swinging.
                    const float back = static_cast<float>(std::clamp(speed / 10, -1., 1.));
                    player.camera = {.045f + .03f * bump, -.05f - .21f * back, .997f - .17f * std::abs(back)};
                    player.native = road - 6 * back + 2 * bump;
                    const float seen = player.Step(CameraPosture::Truck, cab);
                    off = std::max(off, core::Length(Seen(player.view, At(cab, decima::kCapFromDriver)) - rest));
                    Check(Same(seen, Left({cab.forward.x, cab.forward.y, 0}), .02f), "the view keeps to the front of the cab");
                    Check(player.view.axis_up[2] == 1 && player.view.axis_forward[2] == 0, "and level");
                }
                Check(off < (hills ? .025f : .005f), "gas, brakes, reverse, bumps and slopes leave the lever where the hand has it");
            }
        }
    }
    ds2::SetPlayerFit(saved);
}

void GettingInAndOutOfTheCab() {
    const auto saved = ds2::PlayerFit();
    core::Fit level;
    level.Set(core::FitKey::TruckSeat, 0);  // the eyes at the game's own seat
    ds2::SetPlayerFit(level);
    // On a side slope the first frame already has the lever where a level cab has it.
    Player slope;
    slope.native = 60;
    slope.camera = {.045f, -.05f, .997f};
    const auto leaning = Body(60, 12, 14);
    slope.Step(CameraPosture::Truck, leaning);
    slope.camera = {.1f, -.3f, .85f};
    slope.Step(CameraPosture::Truck, leaning);
    const auto lever = Seen(slope.view, At(leaning, decima::kCapFromDriver));
    Check(core::Length(lever - (decima::kCapFromDriver - core::Vec3{0, 0, .997f})) < .02f, "a truck on a slope has its lever in reach");

    Player player;
    player.Walk(150);
    player.camera = {.045f, -.05f, .997f};
    player.native = 60;
    // He sits down looking at the door. The view comes to the road whole, in one frame that nobody sees (ds2/cab_turn.h).
    int turns = 0;
    for (const double end = player.now + 2.5; player.now < end;) {
        const float before = player.seen;
        if (Same(player.Step(CameraPosture::Truck, Body(60)), before)) continue;
        ++turns;
        Check(player.steady.cab_light(player.now) == 0 && player.steady.cab_light(player.now + .19) == 0, "the view turns in the dark");
    }
    Check(turns == 1 && Same(player.seen, 60) && player.steady.cab_light(player.now) == 1, "in the cab the road is ahead");
    // A few degrees are made before his eyes, and softly.
    Player nearly;
    nearly.Walk(63);
    nearly.camera = {.045f, -.05f, .997f};
    nearly.native = 60;
    Check(nearly.Go(CameraPosture::Truck, Body(60), .1) < 1 && nearly.steady.cab_light(nearly.now) == 1, "a small turn darkens nothing");
    Check(nearly.Go(CameraPosture::Truck, Body(60), 2) < 1 && Same(nearly.seen, 60), "and ends at the road too");
    player.stick = 45;
    player.Step(CameraPosture::Truck, Body(60));
    player.camera = {0, 0, 1};
    player.Step(CameraPosture::Truck, Body(65), false, 5);
    Check(Same(player.seen, 20), "after a menu the view is where the player had turned it in the cab");
    const auto at = player.view.position;
    player.native = -100;
    player.camera = {0, 0, 1.72f};
    const float off = player.seen;
    player.Step(CameraPosture::OnFoot, Body(65), true);
    Check(Same(player.seen, off), "getting out leaves the view where it looks");
    player.Go(CameraPosture::OnFoot, Body(65), 1, true);
    Check(Same(player.seen, off) && Near(player.view.position[2], 1.72, .01) && Near(at[2], 1, .01), "with the height of standing");
    // The report of the vehicle's camera is late for two frames under full gas, with the native camera pulled back.
    Player late;
    late.native = 60;
    late.camera = {.045f, -.05f, .997f};
    late.Go(CameraPosture::Truck, Body(60), 1);
    late.camera = {.075f, -.26f, .83f};
    late.Go(CameraPosture::Truck, Body(60), .5);
    late.Go(CameraPosture::Unspecified, Body(60), .04);
    late.Step(CameraPosture::Truck, Body(60));
    Check(Apart(late.view.position, At(Body(60), {0, 0, .997f})) < .003, "a late report does not lose the seat");
    // Out for a while, and into a seat of another height.
    late.camera = {0, 0, 1.72f};
    late.Go(CameraPosture::OnFoot, Body(60), 1, true);
    late.camera = {0, 0, 1.2f};
    late.Step(CameraPosture::Truck, Body(60));
    Check(Apart(late.view.position, At(Body(60), {0, 0, 1.2f})) < .003, "the next ride has its own seat");
    // The truck rolls onto its side and its roof. The native camera stays nearly upright over the driver: in 024 the cab leaned
    // 1.8 degrees and the camera went with it for a third of that.
    for (const bool nose : {false, true}) {
        Player rolled;
        rolled.native = 60;
        std::optional<core::Vec3> before;
        for (float over = 0; over <= 180; over += 5) {
            const auto cab = nose ? Body(60, over, 0) : Body(60, 0, over);
            rolled.camera = cab.Direction({0, 0, .997f});
            rolled.Step(CameraPosture::Truck, cab);
            const auto eyes = cab.Point(rolled.view.position);
            Check(core::Length(eyes - core::Vec3{0, 0, .997f}) < .5f, "a truck that rolls over keeps the eyes in its cab");
            Check(!before || core::Length(eyes - *before) < .08f, "without a jump");
            Check(over < 150 || core::Length(eyes - core::Vec3{0, 0, .997f}) < .003f, "and on its roof they are at the seat");
            before = eyes;
        }
    }
    // A camera that is somewhere else is not the driver's.
    player.camera = {3, 0, 1};
    player.Step(CameraPosture::Truck, Body(65));
    Check(Apart(player.view.position, At(Body(65), {3, 0, 1})) < .001, "a native view away from the driver is left to the game");
    ds2::SetPlayerFit(saved);
}

// The game turns the body round to the rungs, also at the top, where the player walks up to the drop and climbs down backwards.
void TheRungsAreBeforeThePlayer() {
    constexpr float kLadder = 130;
    for (const double hz : {30., 45., 72., 90., 120.}) {
        for (const float walked : {kLadder, kLadder + 40, kLadder + 180, kLadder - 170, kLadder + 95}) {
            Player player;
            player.frame = 1 / hz;
            player.Walk(walked);
            // The body takes 0.6 s to turn and the climb goes on. The game's own camera follows the look, or goes its own way.
            float most = 0;
            const int frames = static_cast<int>(3 * hz), turning = static_cast<int>(.6 * hz);
            for (int i = 1; i <= frames; ++i) {
                const float part = std::min(1.f, static_cast<float>(i) / static_cast<float>(turning));
                const float before = player.seen;
                player.native = walked + 20 * std::sin(.1f * static_cast<float>(i));
                player.Step(CameraPosture::Ladder, Body(walked + Wrapped(kLadder - walked) * part, 0, 0, {0, 0, .01 * i}));
                most = std::max(most, std::abs(Wrapped(player.seen - before)));
            }
            Check(Same(player.seen, kLadder, .5f), "the ladder is straight ahead, up and down");
            Check(static_cast<double>(most) <= 121 / hz + .01, "and the view came there without a jump");
            // The stick still turns the view, and the ladder does not pull it back.
            player.stick += 45;
            Check(Same(player.Step(CameraPosture::Ladder, Body(kLadder)), kLadder - 45, .5f), "a turn by stick is the player's");
            player.Go(CameraPosture::Ladder, Body(kLadder), 2);
            Check(Same(player.seen, kLadder - 45, .5f), "and it stays");
            player.native = player.seen;
            player.Go(CameraPosture::OnFoot, Body(kLadder), 1, true);
            Check(Same(player.seen, kLadder - 45, .5f), "the walk goes on where the player looks");
        }
    }
    // A glance aside is no way to stand. A head that is turned farther has the ladder before its face.
    for (const float head : {-25.f, 0.f, 25.f, 90.f, -120.f}) {
        Player player;
        player.Walk(kLadder + 180);
        player.head = head;
        player.Go(CameraPosture::Ladder, Body(kLadder), 3);
        const auto tracked = decima::TrackHead(player.view, Head(head));
        Check(tracked && Same(Left(tracked->axis_forward), std::abs(head) < 34 ? kLadder + head : kLadder, .5f),
              "the rungs are before the player, however he stands in the room");
        player.head = 0;
        const float neutral = player.Step(CameraPosture::Ladder, Body(kLadder));
        player.Go(CameraPosture::Ladder, Body(kLadder), 1);
        Check(Same(player.seen, neutral), "and turning the head afterwards turns nothing else");
    }
}

// He gets on with the rungs before his eyes, and nothing turns him the last degrees.
void RungsInSightTurnNobody() {
    constexpr float kLadder = 130;
    struct Entry { float walked, head; bool turns; };
    for (const double hz : {30., 72., 120.}) {
        for (const auto [walked, head, turns] : {Entry{kLadder + 30, 0, false}, Entry{kLadder - 30, 0, false}, Entry{kLadder + 50, -40, false},
                                                 Entry{kLadder + 90, -90, false}, Entry{kLadder + 20, 30, true}, Entry{kLadder + 40, 0, true}}) {
            Player player;
            player.frame = 1 / hz;
            player.Walk(walked);
            player.head = head;
            const float before = player.Step(CameraPosture::OnFoot, Body(walked), true);
            float most = 0;
            const int turning = static_cast<int>(.6 * hz);
            for (int i = 1; i <= 5 * turning; ++i) {
                const float part = std::min(1.f, static_cast<float>(i) / static_cast<float>(turning));
                const float seen = player.seen;
                player.Step(CameraPosture::Ladder, Body(walked + (kLadder - walked) * part));
                most = std::max(most, std::abs(Wrapped(player.seen - seen)));
            }
            Check(turns ? !Same(player.seen, before, 5) : Same(player.seen, before) && most < .1f,
                  "the view turns only to rungs that the player does not see");
            // The stick, a glance and the sway of the body on the way do not start it later.
            player.stick += 60;
            player.head = 50;
            const float left = player.Step(CameraPosture::Ladder, Body(kLadder));
            for (int i = 0; i < 3 * static_cast<int>(hz); ++i) player.Step(CameraPosture::Ladder, Body(kLadder + .3f * std::sin(.5f * static_cast<float>(i))));
            Check(Same(player.seen, left, .7f), "and never because he looks about");
        }
    }
    // While the game shows its own camera nobody sees the view turn, so it is all there when that ends (S093/001).
    Player hidden;
    hidden.Walk(kLadder + 163);
    Check(Same(hidden.Step(CameraPosture::Ladder, Body(kLadder), false, 1), kLadder), "no turn is left over for the player to see");
}

// The game holds its camera over the climber too, and it leaves that place as he looks down.
void LookingDownFromTheLadder() {
    Player player;
    player.Walk(0);
    const auto body = Body(0, 0, 0, {5, 6, 7});
    player.camera = {0, 0, 1.60f};
    player.Go(CameraPosture::Ladder, body, 2);
    const auto rest = player.view.position;
    Check(player.steady.placed() && std::abs(rest[2] - 8.65) < .1, "the eyes are over the climber");
    for (const core::Vec3 off : {core::Vec3{0, .20f, 1.55f}, core::Vec3{0, .55f, 1.35f}, core::Vec3{.3f, -.2f, 1.2f}}) {
        player.camera = off;
        for (int i = 0; i < 60; ++i) {
            player.Step(CameraPosture::Ladder, body);
            Check(player.steady.placed() && Apart(player.view.position, rest) < .03, "and stay there as the player looks down");
        }
    }
    player.camera = {3, 0, 1.6f};
    player.Step(CameraPosture::Ladder, body);
    Check(!player.steady.placed(), "a camera that is somewhere else is the game's");
    // From the first frame, looking down with no room ahead.
    ds2::SteadyCamera first;
    decima::ViewFrustum down{};
    const float pitch = Radians(-60);
    down.position = {5, 6, 7 + 1.45};
    down.axis_forward = {0, std::cos(pitch), std::sin(pitch)};
    down.axis_right = {1, 0, 0};
    down.axis_up = {0, -std::sin(pitch), std::cos(pitch)};
    first.Follow(down, body, Head(0), 0, true, 1, 7, CameraPosture::Ladder);
    Check(first.placed(), "also when he gets on with his eyes on the ground");
}

// The rider and the floating carrier should both stay visible.
void TheEyesStayOverTheRiderOfACarrier() {
    const auto body = Body(30, 0, 0, {5, 6, 7});
    const auto over = [&](const Player& player) {
        return std::hypot(player.view.position[0] - body.position[0], player.view.position[1] - body.position[1]);
    };
    Player player;
    player.Walk(30);
    player.camera = {.1f, .55f, 1.3f};  // the rider leans, and the game's camera leans with him
    player.Go(CameraPosture::Floater, body, 1, true);
    Check(player.steady.placed() && over(player) < .001 && player.view.position[2] - body.position[2] > 1.2,
          "the eyes stay over the rider's feet");
    Check(Same(player.seen, 30), "and look where he looked");
    Check(!player.steady.crouched(player.now), "bent knees on a carrier are not the game's crouch");
    player.camera = {0, 1.4f, 1.3f};
    player.Step(CameraPosture::Floater, body, true);
    Check(!player.steady.placed(), "a camera that is somewhere else is the game's");
}

// Place the view within reach of the bar.
void TheEyesOfARiderComeToTheBar() {
    const auto body = Body(30, 0, 0, {5, 6, 7});
    const auto from_root = [&](const Player& player) { return body.Point(player.view.position); };
    Player player;
    player.Walk(30);
    player.camera = {0, 0, 1.25f};
    auto last = player.view.position;
    const auto ride = [&](CameraPosture posture, double seconds) {
        double most = 0;
        for (double t = 0; t < seconds; t += player.frame) {
            player.Step(posture, body, true);
            most = std::max(most, std::hypot(player.view.position[0] - last[0], player.view.position[1] - last[1]));
            last = player.view.position;
        }
        return most;
    };
    player.Step(CameraPosture::Unspecified, body, true);
    last = player.view.position;
    const double walking = from_root(player).z;
    Check(ride(CameraPosture::Rider, 3) < .01, "they come without a jump");
    const auto there = from_root(player);
    Check(std::abs(there.x) < .001f && std::abs(there.y - .20f) < .002f && std::abs(there.z - walking + .09) < .02, "a hand nearer to the bar, straight ahead, and 9 cm lower");
    player.head = 60;
    player.Step(CameraPosture::Rider, body, true);
    Check(std::abs(from_root(player).y - .20f) < .002f, "and stay there as he looks aside");
    Check(ride(CameraPosture::OnFoot, 3) < .01 && std::abs(from_root(player).y) < .002f, "off it they are over his feet again");
}

}  // namespace

int main() {
    TheEyesOfARiderComeToTheBar();
    TheBoardIsAheadOnceThePlayerIsOnIt();
    TheViewTurnsWithTheBoardAndNotWithTheGamesCamera();
    ABendOnTheBoardLeavesTheEyesOverIt();
    ABendOnRisingGroundDoesNotJoltTheEyes();
    TheStickTurnsTheViewOnTheBoard();
    GettingOffLeavesNothingBehind();
    OddFramesOfARide();
    TheFirstStepOffTheBoardGoesWhereThePlayerLooks();
    TheSeatLeansWithTheCab();
    ATrunkThatGrowsLeavesTheEyesInTheSeat();
    GasDoesNotTakeTheLeverAway();
    GettingInAndOutOfTheCab();
    TheRungsAreBeforeThePlayer();
    RungsInSightTurnNobody();
    LookingDownFromTheLadder();
    TheEyesStayOverTheRiderOfACarrier();
}
