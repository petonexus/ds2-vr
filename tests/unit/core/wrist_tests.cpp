// The screen that the left wrist brings up: what it is cut from, how it is laid out, where the back of the wrist lies and
// when the screen shows.
#include "core/wrist.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <utility>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "wrist: %s\n", what);
    std::exit(1);
}

bool Near(core::Vec3 a, core::Vec3 b) { return core::Length(a - b) < 1e-4f; }
core::Vec3 Unit(core::Vec3 v) { return v * (1 / core::Length(v)); }
bool Close(float a, float b) { return std::abs(a - b) < 1e-4f; }

// The edges of a part of the screen.
float Left(const core::ScreenPart& part) { return part.x - part.width / 2; }
float Right(const core::ScreenPart& part) { return part.x + part.width / 2; }
float Top(const core::ScreenPart& part) { return part.y + part.height / 2; }
float Bottom(const core::ScreenPart& part) { return part.y - part.height / 2; }

bool Apart(const core::PixelRect& a, const core::PixelRect& b) {
    return a.left + a.width <= b.left || b.left + b.width <= a.left || a.top + a.height <= b.top || b.top + b.height <= a.top;
}

void Inspection() {
    using core::WristReader;
    for (const auto [w, h] : {std::pair{3072u, 1728u}, {3440u, 1440u}, {4096u, 2304u}, {1919u, 1079u}}) {
        const auto size = core::WristRectsOf(w, h).status;
        const auto first = WristReader::Crop(w, h, 1), last = WristReader::Crop(w, h, 25);
        const auto objective = WristReader::Crop(w, h, WristReader::kObjectives);
        Check(!objective.left && !objective.top && objective.width == w / 2 && objective.height == h / 4 && objective.width > first.width,
              "the first page spans the objective area without resizing the other crops");
        Check(!first.left && !first.top && last.left + last.width == w && last.top + last.height == h,
              "the watch reaches the four edges of the source HUD");
        for (unsigned n = 1; n <= 25; ++n) {
            const auto box = WristReader::Crop(w, h, n);
            Check(box.width == size.width && box.height == size.height && box.left + box.width <= w && box.top + box.height <= h,
                  "the inspection uses the existing wrist surface at native resolution");
            if (n % 5) Check(WristReader::Crop(w, h, n + 1).left + w / 12 < box.left + box.width,
                             "adjacent columns overlap to read an icon across the boundary");
            if (n <= 20) Check(WristReader::Crop(w, h, n + 5).top + h / 10 < box.top + box.height,
                               "adjacent rows overlap");
        }
        Check(!WristReader::Crop(w, h, 0).width && !WristReader::Crop(w, h, WristReader::kWhole + 1).width, "invalid requests have no pixels");
    }
    WristReader reader;
    const core::Pose head{};
    const core::Vec3 rest{0, 0, -.5f}, closer{0, 0, -.425f};
    Check(!reader.Follow(true, rest, head, 1000) && reader.ready(), "the first frame learns the resting reach");
    // The magnifier is gone: bringing the wrist closer, as far as the face, opens nothing.
    for (unsigned ms = 1010; ms <= 1500; ms += 10)
        Check(!reader.Follow(true, ms < 1250 ? closer : core::Vec3{0, 0, -.3f}, head, ms) && !reader.tile() && !reader.awaiting(),
              "a pull of the wrist toward the face does not open a loupe");

    WristReader notice;
    notice.Follow(true, rest, head, 2300);
    const auto visit = notice.request();
    Check(notice.Current(visit, 50, true), "the requested native notice may show");
    for (unsigned ms = 2400; ms <= 2800; ms += 100) notice.Follow(true, rest, head, ms);
    Check(!notice.Current(visit, 50, true), "a retained native notice expires without a newly sampled crop");
    notice.Follow(false, rest, head, 2810);
    notice.Follow(true, rest, head, 2820);
    Check(!notice.Current(visit, 51, true) && notice.request() != visit, "reopening refuses a previous visit's notice");
    Check(!notice.Follow(true, {0, 0, -.43f}, head, 2830), "and a pull does not turn the notice into a loupe");

    core::WristSampler sampler;
    Check(sampler.Due(13, 1000) && !sampler.Due(24, 1010) && !sampler.Due(25, 1124) && sampler.Due(25, 1125),
          "changing tiles does not bypass the eight samples per second budget");
    Check(sampler.Due(0, 1126) && sampler.Due(0, 1127), "normal wrist copies keep the existing cadence");
    Check(!sampler.Due(WristReader::kObjectives, 1200, false), "a retained HUD cannot satisfy a new objective sample");
    Check(sampler.Due(WristReader::kObjectives, 1201, true), "a skipped retained HUD does not delay a fresh objective");
    for (unsigned tile : {1u, 2u, 3u, 6u, 7u, 8u})
        Check(!sampler.Due(tile, 1326, false), "the old objective must also disappear through overlapping grid tiles");
    Check(!sampler.Due(13, 1326, false) && !sampler.Due(0, 1327, false),
          "neither the loupe nor the notice accepts a retained HUD from the producer");
}

void Rects() {
    for (const auto [width, height] : {std::pair{3440u, 1440u}, {1920u, 1080u}}) {
        const auto [status, notices, prompts] = core::WristRectsOf(width, height);
        for (const auto& rect : {status, notices, prompts}) {
            Check(rect.width > width / 10 && rect.height > height / 20 && rect.left + rect.width <= width &&
                      rect.top + rect.height <= height, "each part is inside the picture and big enough to read");
        }
        Check(status.left + status.width < width / 2 && status.top + status.height < height / 2, "the cargo at the top left");
        Check(notices.left > width / 2 && notices.top + notices.height < height / 2, "the notices at the top right");
        Check(prompts.left > width / 4 && prompts.left < width / 2 && prompts.left + prompts.width > width * 3 / 4 &&
                  prompts.top > height / 2, "the prompts low across the middle, to the right");
        Check(Apart(status, notices) && Apart(status, prompts) && Apart(notices, prompts) &&
                  Apart(prompts, core::SubtitleRect(width, height)), "no part takes another's, nor the subtitles'");
    }
    Check(core::WristRectsOf(32, 32).prompts.width == 0, "a picture too small holds none");
}

// A left grip whose back of the hand and fingers point these ways. OpenXR: the palm faces +X, the fingers run along -Y and
// the thumb along -Z (as arm_retarget.cpp reads the same pose).
core::Pose Grip(core::Vec3 back, core::Vec3 fingers, core::Vec3 at) {
    const auto x = back * -1, y = fingers * -1;
    return {core::FromAxes(x, y, core::Cross(x, y)), at};
}

core::Pose Looking(core::Vec3 from, core::Vec3 to) {
    const auto z = Unit(from - to), x = Unit(core::Cross({0, 1, 0}, z));
    return {core::FromAxes(x, core::Cross(z, x), z), from};
}

void Lies() {
    const auto grip = Grip({0, 1, 0}, {1, 0, 0}, {0, 1.2f, -0.3f});
    const auto panel = core::WristPanel(grip);
    Check(Near(panel.position, {-0.03f, 1.25f, -0.3f}), "the panel lies in the middle of the back of the hand, not beside it");
    Check(Near(core::Rotate(panel.orientation, {0, 0, 1}), {0, 1, 0}) && Near(core::Rotate(panel.orientation, {1, 0, 0}), {1, 0, 0}),
          "facing out of the back of the hand, its lines toward the fingers");
    Check(Near(core::Rotate(panel.orientation, {0, 1, 0}), {0, 0, -1}), "their tops away from the body when the forearm lies across it");
}

// The top of the monitor as the viewer sees it: the head's up, laid flat on the panel's plane.
float OffUp(const core::Pose& panel, const core::Pose& head) {
    const auto z = core::Rotate(panel.orientation, {0, 0, 1}), up = core::Rotate(head.orientation, {0, 1, 0});
    const auto flat = Unit(up - z * core::Dot(up, z)), top = core::Rotate(panel.orientation, {0, 1, 0});
    return std::acos(std::clamp(core::Dot(flat, top), -1.f, 1.f)) * 180 / std::numbers::pi_v<float>;
}

void ReadsUpright() {
    const core::Vec3 eyes{0, 1.6f, 0}, hand{-0.05f, 1.25f, -0.35f};
    struct Lie { core::Vec3 back, fingers; const char* what; };
    const Lie lies[]{{{0, 1, 0}, {1, 0, 0}, "forearm across the body"},
                     {{-.5f, .5f, .70710678f}, {.70710678f, .70710678f, 0}, "forearm at 45 degrees"},
                     {{0, 0, 1}, {0, 1, 0}, "fingers straight up"},
                     {{0, 0, 1}, {-1, 0, 0}, "fingers to the left"}};
    for (const auto& lie : lies) {
        const auto panel = core::WristPanel(Grip(lie.back, lie.fingers, hand));
        const auto head = Looking(eyes, panel.position);
        core::WristRoll roll;
        const auto shown = roll.Follow(panel, core::Rotate(head.orientation, {0, 1, 0}), 1000);
        if (OffUp(shown, head) >= 15) std::fprintf(stderr, "wrist: %s: %.0f degrees off\n", lie.what, OffUp(shown, head));
        Check(OffUp(shown, head) < 15, "the monitor's top follows the viewer's up");
        Check(Near(shown.position, panel.position) && Near(core::Rotate(shown.orientation, {0, 0, 1}), core::Rotate(panel.orientation, {0, 0, 1})),
              "turning in its plane keeps it where it is and facing out of the back of the hand");
    }
    // Back of the hand up and the head level: the panel is edge-on, the viewer's up lies along its normal and the roll stays.
    const auto panel = core::WristPanel(Grip({0, 1, 0}, {0, 0, -1}, hand));
    const auto level = Looking(eyes, {0, 1.6f, -2});
    core::WristRoll roll;
    const auto looked = Looking(eyes, panel.position);
    const auto before = roll.Follow(panel, core::Rotate(looked.orientation, {0, 1, 0}), 1000);
    const auto edge = roll.Follow(panel, core::Rotate(level.orientation, {0, 1, 0}), 1010);
    Check(Near(core::Rotate(edge.orientation, {0, 1, 0}), core::Rotate(before.orientation, {0, 1, 0})), "edge-on, the monitor keeps its last roll");
    // Near edge-on it goes at 0.2 of a unit and comes back only above 0.35.
    core::WristRoll hysteresis;
    const auto lying = core::WristPanel(Grip({0, 1, 0}, {1, 0, 0}, hand));
    const auto top = [&](core::Vec3 up, std::uint64_t now) { return core::Rotate(hysteresis.Follow(lying, up, now).orientation, {0, 1, 0}); };
    const auto own = core::Rotate(lying.orientation, {0, 1, 0});
    Check(Near(top({0, 1, 0}, 1000), own) && Near(top({.3f, 1, 0}, 1010), own), "a viewer's up of 0.3 of a unit leaves it as it was");
    Check(Near(top({.4f, 1, 0}, 1020), core::Rotate(lying.orientation, {1, 0, 0})), "and 0.4 of a unit takes it back");
    // A turn of the hand is followed smoothly, not in one step.
    core::WristRoll smooth;
    const auto up = core::Rotate(looked.orientation, {0, 1, 0});
    smooth.Follow(core::WristPanel(Grip({0, 0, 1}, {0, 1, 0}, hand)), up, 1000);
    const auto turned = core::WristPanel(Grip({0, 0, 1}, {-1, 0, 0}, hand));
    Check(OffUp(smooth.Follow(turned, up, 1010), looked) > 15, "a turn of the hand is followed smoothly, not in one step");
    Check(OffUp(smooth.Follow(turned, up, 3000), looked) < 15, "and settles on the viewer's up");
}

// The rounds: on the back of the wrist that holds the gun, turned to the eyes however the hand is turned.
void CountsRounds() {
    const core::Vec3 eyes{0, 1.6f, 0};
    for (const bool right : {true, false}) {
        const float out = right ? 1.f : -1.f;
        // A gun held out: the thumb up, the fingers ahead and the back of the hand to its own side. For the right hand the
        // palm faces -X of the grip.
        const core::Vec3 at{out * .15f, 1.3f, -.4f};
        const auto held = core::Pose{core::FromAxes({1, 0, 0}, {0, 0, 1}, {0, -1, 0}), at};
        const auto head = Looking(eyes, {0, 1.4f, -2});
        const auto panel = core::WristCounter(held, right, head);
        Check(Near(panel.position, at + core::Vec3{out * .05f, 0, .06f}), "out of the back of that hand and up the arm, clear of the gun");
        for (const auto turn : {0.f, 1.2f, -2.f}) {
            const float half = turn / 2;
            const auto turned = core::Pose{core::Multiply({0, 0, std::sin(half), std::cos(half)}, held.orientation), at};
            if (!right) {
                const auto watch = core::WristPanel(turned), bar = core::WristLoad(turned, head);
                const auto above = core::Rotate(bar.orientation, {0, 1, 0});
                Check(core::Dot(bar.position - watch.position, above) > .08f, "the case bar clears even the watch with both batteries");
                Check(OffUp(bar, head) < 1, "the case bar is upright after the wrist turns");
            }
            const auto shown = core::WristCounter(turned, right, head);
            const auto front = core::Rotate(shown.orientation, {0, 0, 1});
            Check(core::Dot(front, Unit(eyes - shown.position)) > .999f, "its front looks at the eyes");
            Check(OffUp(shown, head) < 1, "and its top follows the viewer's up");
        }
    }
}

void WholeInterface() {
    core::WristReader reader;
    const auto all = core::WristReader::Crop(3440, 1440, core::WristReader::kWhole);
    Check(all.left == 0 && all.top == 0 && all.width == 3440 && all.height == 1440, "the ear asks for the whole interface");
    Check(!reader.Whole(true, 7, core::WristReader::kWhole) && core::WristReader::TileOf(reader.request()) == core::WristReader::kWhole,
          "the picture of an older visit is not shown");
    Check(!reader.Whole(true, 8, 0) && reader.Whole(true, 9, core::WristReader::kWhole), "a new copy of the whole is");
    Check(!reader.Whole(false, 9, core::WristReader::kWhole) && !reader.request(), "and leaving stops the copies");
}

void Shows() {
    const core::Vec3 eyes{0, 1.6f, 0}, wrist{0, 1.25f, -0.35f};
    const auto toward = Unit(eyes - wrist);
    const auto tilted = [&](float degrees) {  // the back of the hand, turned this far from the eyes about the forearm
        const float a = degrees * std::numbers::pi_v<float> / 180;
        return Unit(toward * std::cos(a) + core::Cross({1, 0, 0}, toward) * std::sin(a));
    };
    const auto panel_of = [&](float degrees, core::Vec3 at) { return core::WristPanel(Grip(tilted(degrees), {1, 0, 0}, at)); };
    const auto look_at = [&](const core::Pose& panel) { return Looking(eyes, panel.position); };

    core::WristGlance glance;
    const auto watch = panel_of(0, wrist);
    Check(glance.Follow(look_at(watch), watch), "the back of the wrist turned to the eyes, and looked at, shows it");
    const auto palm_up = panel_of(180, wrist);
    Check(!glance.Follow(look_at(palm_up), palm_up), "the palm turned up does not");
    Check(!glance.Follow(Looking(eyes, {0, 1.6f, -2}), watch), "nor a wrist that the head does not look at");
    const auto half = panel_of(42, wrist);
    core::WristGlance fresh;
    Check(!fresh.Follow(look_at(half), half), "a wrist half turned does not take hold");
    Check(glance.Follow(look_at(watch), watch) && glance.Follow(look_at(half), half), "but does not let go at once either");
    const auto far = panel_of(0, {0, 1.25f, -1.2f});
    Check(!glance.Follow(look_at(far), far), "and a hand held far out shows nothing");

    // Up, the screen needs no look: only the back of the wrist toward the eyes, within reach.
    const auto ahead = Looking(eyes, {0, 1.6f, -2}), up = Looking(eyes, {0, 2.8f, -1.2f}), behind = Looking(eyes, {0, 1.6f, 2});
    const auto away = panel_of(70, wrist);
    core::WristGlance held;
    Check(held.Follow(look_at(watch), watch), "the back of the wrist looked at takes hold");
    Check(held.Follow(ahead, watch), "the head looking straight ahead leaves it up");
    Check(held.Follow(up, watch) && held.Follow(behind, watch), "so does looking up at the screen, or away behind");
    Check(held.Follow(ahead, half), "a wrist half turned, between taking hold and letting go, keeps it too");
    Check(!held.Follow(look_at(away), away), "a wrist turned away lets it go, though the head looks at it");
    Check(!held.Follow(ahead, watch), "and turned back, it takes hold again only when the head looks at it");
    Check(held.Follow(look_at(watch), watch) && !held.Follow(ahead, palm_up), "the palm turned up lets it go, the head looking ahead");
    Check(held.Follow(look_at(watch), watch) && held.Follow(ahead, watch) && !held.Follow(ahead, far), "and a hand held far out, too");
    core::WristFacing monitor;
    Check(monitor.Follow(ahead.position, watch), "turning the wrist shows the monitor on its first frame without a change in gaze");
    Check(monitor.Follow(behind.position, half), "small turn near the boundary does not flicker");
    Check(!monitor.Follow(ahead.position, palm_up), "turning away hides the monitor");
    // Always shown: the back of the hand only has to be turned toward the eyes, at any glance, but never against the face.
    const auto side = panel_of(60, wrist), edge = panel_of(78, wrist), beyond = panel_of(95, wrist), near_face = panel_of(0, {0, 1.5f, -0.1f});
    core::WristFacing always;
    const auto follow = [&](const core::Pose& panel) { return always.Follow(ahead.position, panel, 75, 85, .2f); };
    Check(follow(side), "the always monitor takes hold with the back of the hand turned 60 degrees from the eyes");
    Check(follow(edge), "and keeps it between 75 and 85 degrees");
    Check(!follow(palm_up), "but not with the palm toward the eyes");
    Check(!follow(beyond), "but not once the back of the hand is turned well away");
    Check(!follow(near_face), "nor against the face");
    core::WristFacing watch_only;
    Check(!watch_only.Follow(ahead.position, side), "the same 60 degrees does not show the monitor under today's rule");
    const auto turned = panel_of(55, wrist);
    core::WristFacing firm;
    Check(firm.Hold(eyes, watch, 1000) && firm.Looked(look_at(watch), watch, 1000), "the wrist screen comes up at once");
    Check(firm.Hold(eyes, turned, 1100), "a hand that turns 55 degrees keeps it for as long as it stays there");
    Check(firm.Hold(eyes, turned, 5000) && firm.Looked(look_at(watch), turned, 5000), "also after a while");
    Check(firm.Hold(eyes, palm_up, 5399) && firm.Looked(ahead, watch, 5000), "a slip of the hand or the gaze does not close it");
    Check(firm.Hold(eyes, turned, 5399), "and coming back within the delay needs no new reading pose");
    Check(!firm.Hold(eyes, palm_up, 5799), "a wrist that stays turned away closes it after the delay");
    Check(!firm.Hold(eyes, turned, 5800), "and then it needs the reading pose again");
    core::WristFacing full;
    Check(!full.Hold(eyes, watch, 1000, false) && !full.Hold(eyes, watch, 3000, false), "a full hand does not open it");
    Check(full.Hold(eyes, watch, 3100), "a hand that is free again opens it at once");
    Check(full.Hold(eyes, turned, 3200, false) && full.Hold(eyes, palm_up, 3500, false) && full.Hold(eyes, turned, 3550, false),
          "an open one stays with a hand that fills, with the same delay");
    Check(!full.Hold(eyes, palm_up, 3950, false) && !full.Hold(eyes, watch, 4000, false), "once closed, the full hand does not open it again");
    core::WristFacing gaze;
    Check(gaze.Looked(look_at(watch), watch, 1000) && gaze.Looked(behind, watch, 1399), "a glance aside keeps the gaze");
    Check(gaze.Looked(behind, watch, 60000), "and a long one too, for the wrist is still up");
    Check(!gaze.Looked(behind, watch, 60001, false), "without the switch only 0.4 s of it");
    // He lowers the wrist, and looks elsewhere meanwhile.
    for (const auto& [down, stays] : {std::pair{.10f, true}, std::pair{.20f, false}}) {
        core::WristFacing lowered;
        Check(lowered.Looked(look_at(watch), watch, 1000) && lowered.Looked(behind, watch, 3000), "it stays as he looks away");
        auto sunk = watch;
        sunk.position.y -= down;
        Check(lowered.Looked(behind, sunk, 3100) == stays, stays ? "a hand that sinks 10 cm keeps it" : "one that he lowers by 20 cm ends it");
        if (!stays) Check(!lowered.Looked(behind, watch, 3200) && lowered.Looked(look_at(watch), watch, 3300), "and up again it needs a new look");
    }
    // The hand stays in front with its back up, but as low as his hip, and the player looks at the way ahead.
    for (const core::Vec3 low : {core::Vec3{-.15f, 1.07f, -.30f}, core::Vec3{-.20f, .95f, -.35f}}) {
        const float h = -std::sqrt(.5f);
        const core::Pose back_up{{h, 0, 0, -h}, low};
        core::WristFacing reading;
        Check(reading.Hold(eyes, back_up, 1000) && reading.Looked(Looking(eyes, low), back_up, 1000), "a low hand can be read");
        Check(reading.Looked(ahead, back_up, 1399), "a glance ahead keeps it");
        Check(reading.Hold(eyes, back_up, 1400) && !reading.Looked(ahead, back_up, 1400), "looking ahead over it ends the reading");
    }
    gaze.Drop();
    Check(!gaze.Hold(eyes, palm_up, 1401) && !gaze.Looked(behind, watch, 1401), "a lost hand has no delay");
    const auto reach = panel_of(0, {0, 1.25f, -0.88f});  // 0.95 m from the eyes
    core::WristGlance out;
    Check(!out.Follow(look_at(reach), reach), "a hand beyond 0.9 m does not take hold");
    Check(held.Follow(look_at(watch), watch) && held.Follow(ahead, reach), "but one that drifts a little farther once up keeps it");
    Check(!held.Drop() && !held.Follow(ahead, watch), "lost eyes or a lost hand let it go, and only a new look takes hold");
}

void WhileLookingDown() {
    core::WristScreen screen;
    const core::Vec3 eyes{0, 1.7f, 0};
    const auto aim = [&](float degrees, std::uint64_t now) {
        const float pitch = degrees * std::numbers::pi_v<float> / 180;
        const core::Pose pose{{-std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)}, eyes};
        const auto where = screen.Follow({pose, pose}, now);
        const auto back = eyes - where.position;
        Check(Close(core::Length(back), core::WristScreen::kDistance) &&
              Near(core::Rotate(where.orientation, {0, 0, 1}), Unit(back)), "the wrist screen faces the reader at the same distance");
        return std::asin(Unit(back).y) * 180 / std::numbers::pi_v<float>;
    };
    const auto seen = aim(54, 1000);
    Check(std::abs(seen - 54) < 10, "the cargo screen opens in sight while still looking down at the watch");
    Check(std::abs(aim(51, 1050) - seen) < 0.01f, "a small nod leaves the text steady");
    const auto first = aim(0, 1060);
    Check(first < seen && first > seen * 0.8f, "raising the head brings it up without a jump");
    for (unsigned i = 1070; i < 1960; i += 10) aim(0, i);
    Check(aim(0, 1960) < 1, "the display returns to the horizon with a level look");
    screen.Restart();
    Check(aim(88, 3000) > 64, "a new gesture can start near straight down");
    screen.Restart();
    Check(aim(15, 3010) < 1, "a shallow look keeps clear of the subtitles");
}

void Screen() {
    const float degrees = std::atan(24 * core::WristScreen::kPixel / core::WristScreen::kDistance) * 180 / std::numbers::pi_v<float>;
    Check(std::abs(degrees - 0.8f) < 0.02f, "text 24 pixels tall takes about 0.8 degrees from where the screen stands");

    const auto rects = core::WristRectsOf(3440, 1440);
    const std::array<core::PixelSize, 3> pictures{{{rects.status.width, rects.status.height},
                                                   {rects.notices.width, rects.notices.height},
                                                   {}}};  // the prompts stand in the view, not on the wrist's screen
    const auto [status, notices, prompts] = core::WristScreenLayout(pictures);
    constexpr float kGap = core::WristScreen::kGap;
    Check(Close(status.width, pictures[0].width * core::WristScreen::kPixel) &&
              Close(notices.height, pictures[1].height * core::WristScreen::kPixel), "each part has its picture's size, at so much a pixel");
    Check(prompts.width == 0 && prompts.height == 0, "a prompt takes no room on the wrist's screen");
    Check(Close(Left(notices) - Right(status), kGap), "the cargo at the left, the notices at the right, a small gap between");
    Check(Close(Top(status), Top(notices)), "level at the top, as the game has them");
    Check(Close(Left(status), -Right(notices)) && Close(Top(notices), -Bottom(status)),
          "the whole centred on the place of the screen, with no room kept for a prompt");

    auto only_cargo = pictures, no_cargo = pictures;
    only_cargo[1] = no_cargo[0] = {};
    const auto alone = core::WristScreenLayout(only_cargo), rest = core::WristScreenLayout(no_cargo);
    Check(Close(alone[0].x, 0) && Close(alone[0].y, 0), "a part alone is the whole, so it is centred");
    Check(Close(rest[1].x, 0) && Close(rest[1].y, 0), "with no cargo the notices are the whole, centred");
    const auto none = core::WristScreenLayout({});
    Check(Close(none[0].x, 0) && Close(none[1].y, 0) && none[2].width == 0, "no pictures lay out nothing");
}

}  // namespace

int main() {
    WholeInterface();
    Rects();
    Inspection();
    Lies();
    ReadsUpright();
    CountsRounds();
    Shows();
    Screen();
    WhileLookingDown();
    return 0;
}
