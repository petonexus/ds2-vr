// A scene seen all around the player: a world that never turns or slides by itself, and a dark moment at each new place.
#include "ds2/scene_stand.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

namespace {

using ds2::SceneStand;
using ds2::SceneWay;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "scene stand: %s\n", why);
    std::exit(1);
}

bool Near(double a, double b, double off = 1e-4) { return std::abs(a - b) < off; }

// A camera at `x`, turned to the left and tilted down, both in degrees.
decima::ViewFrustum Camera(double x, float left = 0, float down = 0) {
    const float a = left * std::numbers::pi_v<float> / 180, b = down * std::numbers::pi_v<float> / 180;
    decima::ViewFrustum view{{x, 5, 1.6}, {std::cos(a), std::sin(a), 0}, {-std::sin(a) * std::cos(b), std::cos(a) * std::cos(b), -std::sin(b)},
                             {-std::sin(a) * std::sin(b), std::cos(a) * std::sin(b), std::cos(b)}, .1f, 1000, .02f, -.02f, -.03f, .03f, 0};
    return view;
}

bool Upright(const decima::ViewFrustum& view) {
    return view.axis_up == std::array{0.f, 0.f, 1.f} && view.axis_forward[2] == 0 && view.axis_right[2] == 0 &&
           Near(view.axis_right[0], view.axis_forward[1]) && Near(view.axis_right[1], -view.axis_forward[0]);
}
bool Faces(const decima::ViewFrustum& view, float left) { return Near(view.axis_forward[0], -std::sin(left * std::numbers::pi / 180)) &&
                                                                 Near(view.axis_forward[1], std::cos(left * std::numbers::pi / 180)); }

constexpr std::uint64_t kStep = 33, kLong = 60'000;

// Runs a shot from `from` for `length` and gives its last answer. `at` says where the camera is so long after `from`.
template <class At>
SceneStand::Seen Run(SceneStand& stand, std::uint64_t from, std::uint64_t length, At&& at) {
    SceneStand::Seen last;
    for (std::uint64_t t = 0; t <= length; t += kStep) last = stand.Follow(at(t), false, from + t);
    return last;
}

void Still() {
    SceneStand stand;
    const auto first = stand.Follow(Camera(0, 30, 25), true, 1000);
    Check(first.way == SceneWay::Around && first.moved && first.light == 0, "a scene comes out of the dark");
    Check(Upright(first.view) && Faces(first.view, 30) && first.view.position == Camera(0).position, "upright where the camera is, and facing what it faces");
    Check(stand.Follow(Camera(0, 30, 25), false, 1000 + SceneStand::kInMs / 2).light == .5f, "in a quarter of a second");

    // The camera pans by 30 degrees, tilts, rolls and drifts by less than a metre: the world stays where it is, to the last digit.
    for (std::uint64_t t = 300; t < 20'000; t += kStep) {
        const float part = static_cast<float>(t) / 20'000;
        const auto seen = stand.Follow(Camera(.9 * part, 30 + 30 * part, 25 - 60 * part), false, 1000 + t);
        Check(seen.way == SceneWay::Around && !seen.moved && seen.light == 1, "no dark for a camera that only stirs");
        Check(seen.view.position == first.view.position && seen.view.axis_forward == first.view.axis_forward && Upright(seen.view), "and nothing turns or slides with it");
    }
    auto deeper = Camera(0, 30);
    deeper.near_plane = .3f, deeper.far_plane = 50;
    const auto seen = stand.Follow(deeper, false, 30'000);
    Check(seen.view.near_plane == .3f && seen.view.far_plane == 50, "its depths are the camera's of now");
}

// Where the camera has gone too far, the picture darkens first, and only in the dark does the place change.
void Moves(double far, float turned) {
    SceneStand stand;
    stand.Follow(Camera(0), true, kLong);
    Run(stand, kLong, 6000, [](std::uint64_t) { return Camera(0); });
    const auto to = Camera(far, turned);
    // It takes four pictures to get there: one that is there in the next picture has cut (Unsaid).
    std::uint64_t now = kLong + 6000 + kStep, left = 0;
    float before = 1;
    bool dark = false;
    int step = 0;
    for (const auto end = now + 40 + SceneStand::kOutMs + SceneStand::kInMs + 2 * kStep; now < end; now += 10) {
        const float part = std::min(1.f, static_cast<float>(++step) / 4);
        if (!left && (std::abs(far) * part > SceneStand::kFar || std::abs(turned) * part > SceneStand::kTurned)) left = now;
        const auto seen = stand.Follow(Camera(far * part, turned * part), false, now);
        Check(seen.way == SceneWay::Around, "one new place is no reason for the screen");
        if (!dark && seen.moved) {
            Check(before < .1f && seen.light == 0, "it jumps in the dark alone");
            Check(left && now - left >= SceneStand::kOutMs && now - left < SceneStand::kOutMs + 20, "a moment after the camera left");
            dark = true;
        } else {
            Check(!seen.moved, "and once");
            Check(dark ? seen.light >= before : seen.light <= before, "darker up to there, and lighter from there on");
        }
        Check(seen.view.position == (dark ? to : Camera(0)).position && Faces(seen.view, dark ? turned : 0), "the old place up to there, and then the new one");
        before = seen.light;
    }
    Check(dark && before == 1, "and the light is back");
}

void Cuts() {
    SceneStand stand;
    stand.Follow(Camera(0), true, kLong);
    Run(stand, kLong, 8000, [](std::uint64_t) { return Camera(0); });
    const auto cut = stand.Follow(Camera(40, 180), true, kLong + 8100);
    Check(cut.way == SceneWay::Around && cut.moved && cut.light == 0 && cut.view.position[0] == 40 && Faces(cut.view, 180), "a cut is there at once, in the dark");
    // One that comes while it was going dark anyway takes over.
    stand.Follow(Camera(40.8, 180), false, kLong + 15'967);
    stand.Follow(Camera(41.6, 180), false, kLong + 16'000);
    stand.Follow(Camera(70, 0), true, kLong + 16'050);
    Check(stand.Follow(Camera(70, 0), false, kLong + 16'050 + SceneStand::kOutMs + 10).light > .4f, "and nothing is left of a move that a cut overtook");
}

void Calm() {
    // Shots of two seconds: they stay around him however many there are.
    SceneStand stand;
    for (int shot = 0; shot < 20; ++shot) {
        const auto began = kLong + shot * 2000ull;
        Check(stand.Follow(Camera(10. * shot), true, began).way == SceneWay::Around, "the cuts of a talk are no reason for the screen");
        Check(Run(stand, began + kStep, 1900, [&](std::uint64_t) { return Camera(10. * shot); }).way == SceneWay::Around, "nor is what lies between them");
    }
}

void Restless() {
    // A camera that flies along at 10 m a second would only blink.
    SceneStand stand;
    const auto fly = [](std::uint64_t t) { return Camera(t / 100., 0, 20); };
    stand.Follow(fly(0), true, kLong);
    std::uint64_t t = kStep;
    int places = 0;
    for (; t < 5000; t += kStep) {
        const auto seen = stand.Follow(fly(t), false, kLong + t);
        places += seen.moved;
        if (seen.way != SceneWay::Window) continue;
        Check(seen.moved && seen.light == 1 && seen.view == fly(t), "the screen shows the shot as the camera has it");
        break;
    }
    Check(places == SceneStand::kPlaces && t < 1500, "after a few places in a short time");
    const auto began = t;
    for (; t < began + 30'000; t += kStep) Check(stand.Follow(fly(t), false, kLong + t).way == SceneWay::Window, "it keeps the rest of that shot, however long");
    // The next shot is still, and so is the scene since a while: back around him.
    const auto back = stand.Follow(Camera(900), true, kLong + t);
    Check(back.way == SceneWay::Around && back.moved && back.light == 0 && back.view.position[0] == 900, "up to the next cut");

    // Cuts one after the other: the film goes on around him.
    SceneStand quick;
    for (int shot = 0; shot < 12; ++shot) {
        const auto seen = quick.Follow(Camera(10. * shot), true, kLong + shot * 500ull);
        Check(seen.way == SceneWay::Around && seen.moved && seen.light == 0, "a storm of cuts leaves him where he is, each out of the dark");
    }
}

void Unsaid() {
    // A cut that the game does not tell of: the camera was still, and is elsewhere in the next picture.
    SceneStand stand;
    stand.Follow(Camera(0), true, kLong);
    Run(stand, kLong, 3000, [](std::uint64_t) { return Camera(0); });
    const auto cut = stand.Follow(Camera(12, 90), false, kLong + 3033);
    Check(cut.moved && cut.light == 0 && cut.view.position[0] == 12 && Faces(cut.view, 90), "it is there at once, as with any cut");
    std::uint64_t now = kLong + 3033;
    for (int shot = 0; shot < 8; ++shot) {
        for (const auto end = now + 400; now < end;) Check(stand.Follow(Camera(12 + 10. * shot, 90), false, now += kStep).way == SceneWay::Around, "and no reason for the screen");
    }
    // One that flies so fast that every picture is elsewhere is no row of cuts, or all of it would be dark.
    SceneStand flight;
    const auto fly = [](std::uint64_t t) { return Camera(static_cast<double>(t) / 20); };  // 50 m a second
    flight.Follow(fly(0), true, kLong);
    unsigned dark = 0, pictures = 0;
    for (std::uint64_t t = kStep; t < 1000; t += kStep, ++pictures) dark += flight.Follow(fly(t), false, kLong + t).light < .1f;
    Check(dark < pictures / 2, "a flight is no row of cuts");
}

void Doubled() {
    // The same flight with a camera that the game moves in every second or third picture only: it rests between its steps, and still they are no
    // row of cuts (R41-53 of the review of 26 December 2026). As any flight it goes to the screen, and it stays there up to a cut.
    for (const int each : {2, 3}) {
        SceneStand stand;
        const auto at = [&](int picture) { return Camera(1.1 * (picture / each)); };
        stand.Follow(at(0), true, kLong);
        int picture = 1;
        SceneStand::Seen seen;
        float best = 0;
        for (; picture < 60 && seen.way != SceneWay::Window; ++picture) {
            seen = stand.Follow(at(picture), false, kLong + picture * kStep);
            best = std::max(best, seen.light);
        }
        Check(seen.way == SceneWay::Window && seen.light == 1 && picture * kStep < 1500, "a flight that rests between its steps goes to the screen, and not dark for good");
        for (const int end = picture + 300; picture < end; ++picture)
            Check(stand.Follow(at(picture), false, kLong + picture * kStep).way == SceneWay::Window, "and it keeps the rest of that shot");
        const auto cut = stand.Follow(Camera(900), true, kLong + picture * kStep);
        Check(cut.way == SceneWay::Around && cut.moved && cut.view.position[0] == 900, "up to the next cut");
    }
    // Cuts that the game does not tell of, one every 0.4 s: around him, and each comes out of the dark in time.
    SceneStand cuts;
    cuts.Follow(Camera(0), true, kLong);
    std::uint64_t now = kLong;
    for (int shot = 0; shot < 12; ++shot) {
        SceneStand::Seen seen;
        for (int picture = 0; picture < 12; ++picture) {
            seen = cuts.Follow(Camera(10. * shot), false, now += kStep);
            Check(seen.way == SceneWay::Around && (picture || !shot || (seen.moved && seen.light == 0)), "a cut is there at once, and no reason for the screen");
        }
        Check(seen.light == 1 && seen.view.position[0] == 10. * shot, "and the light is back before the next one");
    }
}

void Straight() {
    const auto level = ds2::Level(Camera(0, 30, 60));
    Check(Upright(level) && Faces(level, 30), "a steep look keeps its heading");
    const auto down = ds2::Level(Camera(0, 70, 90)), up = ds2::Level(Camera(0, 70, -90));
    Check(Upright(down) && Faces(down, 70) && Upright(up) && Faces(up, 70), "straight down or up the picture says where ahead is");
    const auto before = Camera(0, 10);
    Check(Faces(ds2::Level(Camera(0, 70, 90), &before), 10), "or the way that he faced before");
    decima::ViewFrustum broken{};
    Check(Upright(ds2::Level(broken)), "and nothing breaks without axes");
}

void Subject() {
    ds2::SceneSubject subject;
    Check(subject.Follow(3, false, 1000) == 3, "it begins where the shot is sharp");
    const float next = subject.Follow(6, false, 1033);
    Check(next > 3 && next < 3.4f, "within a shot it follows slowly");
    float at = next;
    for (std::uint64_t t = 1066; t < 4000; t += kStep) at = subject.Follow(6, false, t);
    Check(Near(at, 6, .02), "and gets there");
    Check(subject.Follow(1, true, 4033) == 1, "a cut jumps");
    subject.Reset();
    Check(subject.Follow(9, false, 4066) == 9, "and so does another scene");
}

}  // namespace

int main() {
    Still();
    Moves(1.5, 0);
    Moves(0, 50);
    Moves(-3, -120);
    Cuts();
    Calm();
    Restless();
    Unsaid();
    Doubled();
    Straight();
    Subject();
    std::puts("scene stand: all passed");
}
