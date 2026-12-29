// Where the flat screen stands, and how it trades places with the world.
#include "core/screen.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "screen: %s\n", what);
    std::exit(1);
}

bool Near(core::Vec3 a, core::Vec3 b) { return core::Length(a - b) < 1e-4f; }

core::EyePair Eyes(core::Quat turned) {
    const core::Vec3 head{1, 1.7f, 2}, half = core::Rotate(turned, {0.03f, 0, 0});
    return {{turned, head - half}, {turned, head + half}};
}

void Place() {
    constexpr float s = 0.70710678f;
    const core::Quat left{0, s, 0, s};
    for (const auto tilt : {core::Quat{}, core::Quat{0.25881905f, 0, 0, 0.96592583f}, core::Quat{0, 0, 0.25881905f, 0.96592583f},
                            core::Quat{-s, 0, 0, s}}) {
        const auto screen = core::ScreenBefore(Eyes(core::Multiply(left, tilt)), 2.5f);
        Check(Near(screen.position, {-1.5f, 1.7f, 2}), "the screen stands ahead of the head, at its height, however the head is tilted");
        Check(Near(core::Rotate(screen.orientation, {0, 0, 1}), {1, 0, 0}) && Near(core::Rotate(screen.orientation, {0, 1, 0}), {0, 1, 0}),
              "it stands upright and shows its front to the player");
        // The head that put it there looks straight ahead of it, from its place, but for its own tilt.
        const auto head = core::HeadFromEyes(Eyes(core::Multiply(left, tilt))), seen = core::HeadBefore(screen, 2.5f, head);
        Check(Near(seen.position, {}) && Near(core::Rotate(seen.orientation, {0, 0, -1}), core::Rotate(tilt, {0, 0, -1})), "the way back from the screen to the head");
        const auto moved = core::HeadBefore(screen, 2.5f, {left, head.position + core::Vec3{-.5f, .1f, 0}});
        Check(Near(moved.position, {0, .1f, -.5f}) && Near(core::Rotate(moved.orientation, {0, 0, -1}), {0, 0, -1}), "a step to it is a step ahead");
    }
}

void ReadChoice() {
    constexpr auto normal = 16.f / 9;
    const auto ahead = Eyes({});
    const auto original = core::ChoiceScreen(ahead, {}, normal);
    Check(Near(original.pose.position, core::ScreenBefore(ahead, core::kScreenAway).position) &&
          std::abs(original.width - core::ScreenWidth(normal)) < 1e-5f, "ample room keeps the normal viewing size");
    // Turn 18 degrees, look down, and use canted views with different limits at each nose and eyelid.
    const core::Quat yaw{0, .1564345f, 0, .9876883f}, pitch{-.258819f, 0, 0, .9659258f};
    const auto look = core::Multiply(yaw, pitch);
    auto eyes = Eyes(look);
    eyes.left.orientation = core::Multiply(look, {0, .035f, 0, .9993873f});
    eyes.right.orientation = core::Multiply(look, {0, -.035f, 0, .9993873f});
    const std::array<core::Frustum, 2> fields{{{-1.15f, .76f, -.51f, .38f}, {-.67f, 1.08f, -.31f, .52f}}};
    for (const float aspect : {4.f / 3, normal, 21.f / 9, 32.f / 9}) {
        const auto panel = core::ChoiceScreen(eyes, fields, aspect);
        Check(panel.width > core::ScreenWidth(aspect) * .5f && panel.width < core::ScreenWidth(aspect) &&
              std::abs(panel.width / panel.height - aspect) < 1e-5f, "shrink just enough, without stretching the image");
        Check(Near(panel.pose.position, core::HeadFromEyes(eyes).position + core::Rotate(look, {0, 0, -core::kScreenAway})),
              "the choice opens where both eyes are looking");
        for (int i : {0, 1}) {
            const auto eye = i ? eyes.right : eyes.left;
            const auto f = fields[i];
            for (float x : {-.5f, .5f}) for (float y : {-.5f, .5f}) {
                const auto corner = panel.pose.position + core::Rotate(panel.pose.orientation, {panel.width * x, panel.height * y, 0});
                const auto p = core::Rotate(core::Conjugate(eye.orientation), corner - eye.position);
                Check(p.z < 0 && p.x / -p.z > f.left && p.x / -p.z < f.right && p.y / -p.z > f.down && p.y / -p.z < f.up,
                      "all four corners inside each eye, including the inner edge");
            }
        }
    }
}

// S015, 37:54 to 38:24 of the voice: the menu opened 18 degrees to the left of where the headset had its front, he turned
// away, loaded, and pressed the headset's button while he looked at the front.
void CentredWhileLoading() {
    const auto turned = [](float degrees) {
        const float half = degrees * 3.14159265f / 360;
        return Eyes({0, std::sin(half), 0, std::cos(half)});
    };
    core::StandingScreen screen;
    core::Pose at;
    const auto frame = [&](bool opened, float looks, std::uint64_t space, bool tracked = true) {
        const bool moves = screen.Moves(opened, tracked, space);
        if (moves) at = core::ScreenBefore(turned(looks), 2.5f);
        return moves;
    };
    const auto aside = [&](float looks) {
        const auto way = at.position - core::HeadFromEyes(turned(looks)).position;
        return core::Length(way - core::Rotate(core::HeadFromEyes(turned(looks)).orientation, {0, 0, -2.5f}));
    };
    Check(!frame(true, 18, 2, false) && frame(false, 18, 2), "it waits for the head, and opens before it");
    Check(!frame(false, 36, 2) && !frame(false, -12, 2) && aside(18) < 1e-3f, "it stays there as he looks around");
    Check(!frame(false, 0, 3, false) && frame(false, 0, 3) && aside(0) < 1e-3f, "centring the headset brings it before him at once");
    Check(!frame(false, 8, 3) && aside(0) < 1e-3f, "and there it stays again");
}

void FadeOver() {
    core::Fade fade;
    auto shown = fade.Follow(true, 5000);
    Check(shown.flat && shown.changed && shown.light == 0, "the first picture comes out of the dark");
    std::uint64_t now = 5000;
    const auto until = [&](bool flat, auto done) {
        const auto began = now;
        float before = shown.light;
        while (!done()) {
            shown = fade.Follow(flat, now += 10);
            Check(std::abs(shown.light - before) < 0.1f && now < began + 1000, "the light changes step by step");
            before = shown.light;
        }
        return now - began;
    };
    Check(until(true, [&] { return shown.light == 1; }) == core::Fade::kHalfMs && shown.flat, "and is whole after half a fade");
    Check(until(false, [&] { return shown.changed; }) <= core::Fade::kHalfMs && !shown.flat && shown.light == 0,
          "another kind of picture comes only after the dark");
    shown = fade.Follow(false, now += 10);
    Check(shown.light > 0 && !shown.changed, "the dark lasts one frame");
    until(false, [&] { return shown.light == 1; });
    for (int i = 0; i < 4; ++i) shown = fade.Follow(true, now += 10);
    Check(!shown.flat && shown.light < 1, "a menu begins to take over");
    until(false, [&] { return shown.light == 1; });
    Check(!shown.flat, "one that closes at once never shows");
    shown = fade.Follow(true, now += 5000);
    Check(shown.flat && shown.changed, "a long wait is a whole fade, and no more");
    shown = fade.Follow(true, now += 200);
    Check(shown.flat && !shown.changed && shown.light > 0 && shown.light <= 0.5f,
          "a slow first menu frame still leaves a visible step between black and full light");
    shown = fade.Follow(true, now += 200);
    Check(shown.light == 1, "a delayed frame does not stretch the transition beyond one intermediate step");
}

void ConfirmedReturn() {
    core::Fade fade;
    fade.Follow(true, 1000);
    fade.Follow(true, 1060);
    fade.Follow(true, 1120);
    for (auto now = 1130; now < 1180; now += 10) {
        const auto shown = fade.Follow(false, now, true);
        Check(shown.flat && shown.light > 0.5f, "a confirmed transition still eases the flat view");
    }
    const auto first_pair = fade.Follow(false, 1180, true);
    Check(!first_pair.flat && first_pair.changed && first_pair.light == 0.5f,
          "the confirmed pair begins at half light without a blackout");
    Check(fade.Follow(false, 1240).light == 1, "the confirmed pair returns to full light in another half fade");

    fade.Follow(true, 1370, true);
    fade.Follow(true, 1430);
    fade.Follow(true, 1490);
    fade.Follow(false, 1530, true);
    const auto lost = fade.Follow(false, 1550);
    Check(lost.flat && lost.light == 0.5f, "a lost confirmation falls back to the native screen transition");
    const auto unknown = fade.Follow(false, 1610);
    Check(!unknown.flat && unknown.changed && unknown.light == 0, "an unconfirmed return keeps the ordinary fade");
}

void BoardSubmissions() {
    core::BoardPresentation log;
    core::PictureHead screen, pair{11};
    screen.board.exit = pair.board.exit = 1000;
    pair.board.stereo = true;
    pair.pose_lease = 77;
    Check(pair.Names(11, 77) && !pair.Names(11, 78) && !pair.Names(10, 77) && !pair.Names(11, 0),
          "both the sent pose serial and its lease are required for a named board view");
    Check(log.Submit(screen, true, 1, 1297, 0) && log.Submit(pair, false, .5f, 1844, 77) &&
          log.exit == 1000 && log.screen == 1297 && log.stereo == 1844 && log.light == .5f,
          "the first submitted screen and pair belong to the same exit");
    Check(!log.Submit(pair, false, 1, 1855, 77) && log.stereo == 1844 && log.light == .5f,
          "a repeated picture preserves the initial exposure and timestamp");
    Check(!log.Submit({}, true, 1, 92000, false) && log.screen == 1297,
          "a later menu cannot replace a board screen with an unrelated timestamp");
    screen.board.exit = 93000;
    Check(log.Submit(screen, true, 1, 93100, false) && log.exit == 93000 && log.screen == 93100 &&
          !log.stereo && !log.light, "a new exit never reports a pair from the previous exit");
    Check(!log.Submit(pair, false, 1, 93110, 77) && !log.stereo, "a delayed pair from an older exit is ignored");
    pair.board.exit = 93000;
    pair.serial = 0;
    Check(!log.Submit(pair, false, 1, 93120, 77), "an unnamed pair does not certify a return");
    pair.serial = 12;
    pair.board.exit = 94000;
    Check(!log.Submit(pair, false, -1.f, 94100, 77) && log.exit == 93000,
          "an invalid exposure cannot certify a board transition");
    Check(!log.Submit(pair, false, 1, 94100, 0) && log.exit == 93000,
          "a serial absent from the tracked history cannot certify the first stereo view");
    Check(!log.Submit(pair, false, 1, 94100, 78) && log.exit == 93000,
          "repeating a tracked serial under a different lease cannot certify a return");
    pair.pose_lease = 0;
    Check(!log.Submit(pair, false, 1, 94100, 77) && log.exit == 93000,
          "a picture with no camera lease cannot borrow a matching pose serial");
    pair.pose_lease = 77;
    Check(log.Submit(pair, false, 1, 94100, 77) && log.exit == 94000 && !log.screen,
          "a stereo-only transition cannot borrow a screen from an earlier exit");
    screen.board.exit = 94000;
    Check(!log.Submit(screen, true, 1, 94110, false) && !log.screen,
          "a late flat picture cannot turn an already submitted pair into a negative interval");
}

void BoardCameras() {
    const core::PictureHead::BoardView screen{19, {0, 0, 1}, {0, 1, 0}, {}, false};
    auto pair = screen;
    pair.stereo = true;
    pair.position[0] = 0.25;
    Check(core::NearbyBoardViews(screen, pair), "two pictures confirm the same board exit with comparable cameras");
    pair.exit = 20;
    Check(!core::NearbyBoardViews(screen, pair), "an older screen cannot certify the new exit");
    pair.exit = 19;
    pair.stereo = false;
    Check(!core::NearbyBoardViews(screen, pair), "two flat views do not qualify");
    pair.stereo = true;
    pair.position[0] = 1;
    Check(!core::NearbyBoardViews(screen, pair), "a camera jump retains the normal fade");
    pair.position[0] = 0;
    pair.up = {.5f, .8660254f, 0};
    Check(!core::NearbyBoardViews(screen, pair), "a large roll retains the normal fade even when forward agrees");
    pair.up = screen.up;
    pair.forward = {.5f, 0, .8660254f};
    Check(!core::NearbyBoardViews(screen, pair), "a large yaw retains the normal fade");
    pair.forward = {};
    Check(!core::NearbyBoardViews(screen, pair), "missing camera axes retain the normal fade");
}

}  // namespace

int main() {
    Place();
    ReadChoice();
    CentredWhileLoading();
    FadeOver();
    ConfirmedReturn();
    BoardSubmissions();
    BoardCameras();
}
