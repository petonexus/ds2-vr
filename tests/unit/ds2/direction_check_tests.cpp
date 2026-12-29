// What the headset report says of a walk after the board, and the walk brought back to the look.
#include "ds2/direction_check.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <optional>
#include <string>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "direction check: %s\n", why);
    std::exit(1);
}

constexpr float Radians(float degrees) { return degrees * std::numbers::pi_v<float> / 180; }

void TheReportSaysWhereTheWalkWent() {
    const auto has = [](const std::string& text, const char* part) { return text.find(part) != std::string::npos; };
    ds2::DirectionCheck walk;
    const auto step = [&](std::uint64_t tick, double x, double y, float look, std::optional<float> held) {
        walk.Follow({tick, x, y, look, static_cast<float>(Radians(90)), static_cast<float>(Radians(80)), held, held.has_value()});
    };
    step(1000, 0, 0, 0, {});
    Check(walk.Text() == "null", "a player who stands still has no direction");
    // Left of +Y is -X: the player looks along +Y and goes to -X.
    step(1500, -.6, 0, 0, {});
    const auto aside = walk.Text();
    Check(has(aside, "\"travel_off_look\": 90") && has(aside, "\"camera_off_look\": 90") && has(aside, "\"body_off_look\": 80") &&
          has(aside, "\"held_off_look\": null") && has(aside, "\"steered\": false"), "a walk to the side of the look says so");
    step(2000, -1.2, 0, static_cast<float>(Radians(90)), static_cast<float>(Radians(90)));
    const auto ahead = walk.Text();
    Check(has(ahead, "\"steps\": 2") && has(ahead, "\"travel_off_look\": 0") && has(ahead, "\"held_off_look\": 0"),
          "the latest step is measured against the look it was made with");
    Check(has(ahead, "\"ride_base_off_look\": null"), "and no ride is under this walk");
    step(9000, 50, 50, 0, 0.f);
    Check(walk.Text() == ahead, "a gap or a journey between two samples is not a step");
    walk.Follow({9500, 50, 51, 0, 0, 0, 0.f, true, Radians(-75)});
    Check(has(walk.Text(), "\"ride_base_off_look\": -75"), "the yaw a ride left under the camera is in the report");

    ds2::CabCheck cab;
    const auto seen = [](core::Vec3 eyes, core::Vec3 lever, float pitch) { return ds2::CabEyes{eyes, lever, pitch}; };
    cab.Follow(seen({0, 0, 1}, {.3f, .25f, -.8f}, 0), 3.1f);
    cab.Follow(seen({.05f, 0, 1}, {.3f, .375f, -.8f}, .1f), -3.1f);
    cab.Follow({}, 0);
    const auto seat = cab.Text();
    Check(has(seat, "\"frames\": 3") && has(seat, "\"frames_without_cab\": 1") && has(seat, "\"eyes_right_cm\": 5") &&
          has(seat, "\"heading_deg\": 0,"), "the turn to the front as the player gets in is not the game's");
    Check(has(seat, "\"lever_right_cm\": 0,") && has(seat, "\"lever_ahead_cm\": 12.5"), "a lever that moves away from the eyes is in the report");
    for (int i = 0; i < 200; ++i) cab.Follow(seen({0, 0, 1}, {}, 0), 3.1f);
    cab.Follow(seen({0, 0, 1}, {}, 0), -3.1f);
    Check(has(cab.Text(), "\"heading_deg\": 4.7"), "after it the report has the sway of the view in the cab, across a half turn");

    ds2::LeverCheck lever;
    lever.Follow(.0625f, .25f);
    lever.Follow(.002f, 0);
    lever.Lose();
    Check(has(lever.Text(), "\"frames\": 2") && has(lever.Text(), "\"frames_without_lever\": 1") && has(lever.Text(), "\"hand_off_cm\": 6.25,") &&
          has(lever.Text(), "\"joint_read_off_cm\": 25"), "the report has the farthest that the glove was from the lever");
}

// A game that adds what the ride left to the direction it is given, as in S049/003.
void TheWalkAfterTheBoardGoesWhereThePlayerLooks() {
    const auto wrapped = [](float angle) { return std::remainder(angle, 6.2831853f); };
    ds2::LookBase base;
    float left = static_cast<float>(Radians(-74)), look = static_cast<float>(Radians(150)), camera = 0;
    const auto walk = [&](int frames, float turn) {
        for (int i = 0; i < frames; ++i) {
            look += turn;
            const float written = wrapped(look - base.base());
            camera = wrapped(written + left);
            base.Follow(camera, written);
        }
        return std::abs(wrapped(camera - look));
    };
    Check(walk(60, 0) > Radians(73), "a walk that no board came before is left alone");
    base.Arm();
    Check(walk(20, 0) < Radians(1), "off the board the camera comes to the look");
    Check(walk(90, static_cast<float>(Radians(1))) < Radians(1) && walk(30, 0) < Radians(1), "and stays there as the player turns");
    left = 0;
    Check(walk(20, 0) < Radians(1), "once the game drops the old yaw, nothing is taken off any more");
    base.Arm();
    walk(40, 0);
    Check(base.base() == 0, "a board that left nothing changes nothing");
    base.Arm();
    for (int i = 0; i < 200; ++i) base.Follow(1, wrapped(look - base.base()));
    Check(base.base() == 0, "a camera that does not answer is given up");
}

}  // namespace

int main() {
    TheReportSaysWhereTheWalkWent();
    TheWalkAfterTheBoardGoesWhereThePlayerLooks();
}
