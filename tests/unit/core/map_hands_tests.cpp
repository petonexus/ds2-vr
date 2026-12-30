// Closed hands push the map with the left stick and zoom it with the triggers, and a short squeeze still changes the tab.
#include "core/map_hands.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numbers>

namespace {

using core::MapHands;
using core::Vec3;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "map hands: %s\n", why);
    std::exit(1);
}

constexpr std::uint16_t kTabs = core::kPadLeftShoulder | core::kPadRightShoulder;

// Both hands before the player, 40 cm apart, and what the controllers say of them.
struct Rig {
    MapHands hands;
    std::optional<core::Pose> head = core::Pose{{}, {0, 1.7f, 0}};
    std::array<std::optional<Vec3>, 2> at{Vec3{-.2f, 1.2f, -.4f}, Vec3{.2f, 1.2f, -.4f}};
    std::array<std::optional<float>, 2> grip{0.f, 0.f};
    std::uint16_t buttons = 0;
    bool map = true, thumb = false, both = true;
    std::uint64_t now = 1000;

    core::PadSample Step() {
        core::PadSample pad{now, {}, {}};
        pad.keys.buttons = buttons;
        // As xr/pad_sample.cpp makes them.
        if (grip[0] && *grip[0] > .6f) pad.keys.buttons |= core::kPadLeftShoulder;
        if (grip[1] && *grip[1] > .6f) pad.keys.buttons |= core::kPadRightShoulder;
        if (thumb) pad.sticks.left = {0, 20000};
        const auto context = map ? MapHands::Context::Map : MapHands::Context::Menu;
        hands.Follow(head, {MapHands::Hand{at[0], grip[0]}, MapHands::Hand{at[1], grip[1]}}, context, thumb, pad, both);
        now += 10;
        return pad;
    }
    void Move(std::size_t side, Vec3 by) { at[side] = *at[side] + by; }
};

float Push(const core::PadStick& stick) { return std::hypot(stick.x / 32767.f, stick.y / 32767.f); }
bool Rests(const core::PadSample& pad) { return pad.sticks == core::PadSticks{} && pad.keys == core::PadKeys{}; }

void OneHand() {
    for (const std::size_t side : {std::size_t{0}, std::size_t{1}}) {
        Rig rig;
        rig.Step();
        rig.Move(side, {.3f, 0, 0});
        Check(Rests(rig.Step()), "an open hand moves nothing");
        rig.grip[side] = 1.f;
        Check(Rests(rig.Step()), "a hand that has just closed moves nothing, and its button waits");
        rig.Move(side, {.03f, 0, 0});
        Check(Rests(rig.Step()), "3 cm are a tremble");
        rig.Move(side, {.03f, 0, 0});
        const auto slow = rig.Step();
        Check(slow.sticks.left.x < 0 && slow.sticks.left.y == 0 && !slow.keys.buttons, "6 cm to the right push the view to the left, so the map comes along");
        Check(Push(slow.sticks.left) >= MapHands::kLeast, "and past the rest of the stick");
        rig.Move(side, {.06f, 0, 0});
        const auto faster = rig.Step();
        Check(faster.sticks.left.x < slow.sticks.left.x, "farther is faster");
        rig.Move(side, {.5f, 0, 0});
        Check(rig.Step().sticks.left.x == -32767, "up to the whole travel");
        rig.Move(side, {-.62f, -.1f, 0});
        const auto down = rig.Step();
        Check(down.sticks.left.x == 0 && down.sticks.left.y > 0, "back and down pushes the view up: the place where it closed stays");
        rig.grip[side] = 0.f;
        Check(Rests(rig.Step()), "opening the hand stops the map at once, and changes no tab");
        for (int i = 0; i < 40; ++i) Check(Rests(rig.Step()), "nor later");
    }
}

// Round the edge where the map begins to move, a hand that trembles by a centimetre neither starts nor stops it over and over.
void Trembles() {
    Rig rig;
    rig.Step();
    rig.grip[1] = 1.f;
    rig.Step();
    const auto from = *rig.at[1];
    int changes = 0;
    bool was = false;
    for (int i = 0; i < 60; ++i) {
        rig.at[1] = from + Vec3{.036f + (i % 2 ? .006f : -.006f), 0, 0};
        const bool moves = !Rests(rig.Step());
        changes += moves != was;
        was = moves;
    }
    Check(was && changes == 1, "it starts once");
    rig.grip[1] = .5f;
    rig.at[1] = from + Vec3{.1f, 0, 0};
    Check(!Rests(rig.Step()), "a grip that slackens a little still holds");
}

void WhereHeLooks() {
    Rig rig;
    constexpr float kHalf = -std::numbers::pi_v<float> / 4;  // the map is to his right
    rig.head = core::Pose{{0, std::sin(kHalf), 0, std::cos(kHalf)}, {0, 1.7f, 0}};
    rig.Step();
    rig.grip[1] = 1.f;
    rig.Step();
    rig.Move(1, {0, 0, .1f});
    const auto pad = rig.Step();
    Check(pad.sticks.left.x < 0 && std::abs(pad.sticks.left.y) < 100, "right is the right of the player who faces the map");
    rig.head = core::Pose{{}, {0, 1.7f, 0}};
    Check(rig.Step().sticks.left == pad.sticks.left, "and a head that turns meanwhile does not turn the way");
}

void TwoHands() {
    Rig rig;
    rig.Step();
    rig.grip = {1.f, 1.f};
    Check(Rests(rig.Step()), "two hands that close do nothing yet");
    rig.Move(0, {-.015f, 0, 0}), rig.Move(1, {.015f, 0, 0});
    Check(Rests(rig.Step()) && !rig.hands.moves(), "nor 3 cm apart");
    rig.Move(0, {-.05f, 0, 0}), rig.Move(1, {.05f, 0, 0});
    rig.both = false;
    auto pad = rig.Step();
    Check(pad.keys == core::PadKeys{0, 0, 255} && pad.sticks.left == core::PadStick{}, "apart holds the right trigger, and the map stays");
    Check(rig.hands.moves(), "which is a use of both hands");
    rig.Move(0, {.1f, 0, 0}), rig.Move(1, {-.1f, 0, 0});
    pad = rig.Step();
    Check(pad.keys == core::PadKeys{0, 255, 0} && pad.sticks.left == core::PadStick{}, "together holds the left one");
    rig.Move(0, {.2f, .1f, 0}), rig.Move(1, {.2f, .1f, 0});
    pad = rig.Step();
    Check(pad.keys == core::PadKeys{0, 255, 0} && pad.sticks.left == core::PadStick{}, "both going the same way change nothing with idea.mapboth off");
    rig.grip[0] = 0.f;
    Check(Rests(rig.Step()) && !rig.hands.moves(), "one that opens stops the zoom at once, and the map does not jump to the other hand");
    rig.Move(1, {0, .1f, 0});
    Check(rig.Step().sticks.left.y < 0 && rig.hands.moves(), "the other one goes on from where it was then");
    rig.grip[1] = 0.f;
    Check(Rests(rig.Step()) && !rig.hands.moves(), "and stops as it opens");
    for (int i = 0; i < 40; ++i) Check(Rests(rig.Step()), "with no tab after a zoom, however short");
}

// All three at once, and each alone (idea.mapboth).
void CarryAndTurn() {
    const auto turn = [](Rig& rig, float degrees) {  // about the middle between them, clockwise as he sees it
        const float a = degrees * std::numbers::pi_v<float> / 180, c = std::cos(a), s = std::sin(a);
        const auto middle = (*rig.at[0] + *rig.at[1]) * .5f;
        for (auto& at : rig.at) {
            const auto d = *at - middle;
            at = middle + Vec3{d.x * c + d.y * s, d.y * c - d.x * s, d.z};
        }
    };
    Rig rig;
    rig.Step();
    rig.grip = {1.f, 1.f};
    rig.Step();
    turn(rig, 8);
    Check(Rests(rig.Step()) && rig.hands.both(), "8 degrees are a tremble");
    turn(rig, 22);
    auto pad = rig.Step();
    Check(pad.sticks.right.x < 0 && !pad.sticks.right.y && pad.sticks.left == core::PadStick{} && pad.keys == core::PadKeys{},
          "turned to the right like a wheel the map turns to the right, and neither moves nor zooms");
    turn(rig, 30);
    Check(rig.Step().sticks.right.x == -32767, "farther is faster, up to the whole travel");
    turn(rig, -60);
    Check(Rests(rig.Step()), "back where they closed it stops");
    turn(rig, -30);
    Check(rig.Step().sticks.right.x > 0, "and goes the other way");
    turn(rig, 30);
    for (const std::size_t side : {std::size_t{0}, std::size_t{1}}) rig.Move(side, {.1f, .02f * static_cast<float>(side), 0});
    pad = rig.Step();
    Check(pad.sticks.left.x < 0 && pad.sticks.right == core::PadStick{} && pad.keys == core::PadKeys{},
          "gone to the right together, not quite evenly, they only take the map along");
    rig.Move(0, {-.1f, 0, 0}), rig.Move(1, {.1f, 0, 0});
    turn(rig, 30);
    pad = rig.Step();
    Check(pad.sticks.left.x < 0 && pad.sticks.right.x < 0 && pad.keys == core::PadKeys{0, 0, 255}, "moved, turned and apart: all three at once");
    rig.thumb = true;
    Check(rig.Step().sticks.left == core::PadStick{0, 20000}, "his own thumb moves it before the hands");
    rig.thumb = false;
    rig.grip[1] = 0.f;
    Check(Rests(rig.Step()), "one that opens ends all three");
    for (int i = 0; i < 40; ++i) Check(Rests(rig.Step()), "and brings no tab");

    Rig behind;
    behind.at = {Vec3{-.05f, 1.2f, -.5f}, Vec3{.05f, 1.2f, -.3f}};
    behind.Step();
    behind.grip = {1.f, 1.f};
    behind.Step();
    behind.Move(1, {-.05f, .035f, 0});
    Check(behind.Step().sticks.right == core::PadStick{}, "hands that are not beside each other turn nothing");
}

// How many frames of a tab a squeeze of `ms` gives, and that they come in one press after the hand has opened.
int Tab(Rig& rig, std::size_t side, int ms) {
    const auto button = side ? core::kPadRightShoulder : core::kPadLeftShoulder;
    rig.grip[side] = 1.f;
    for (int t = 0; t < ms; t += 10) Check(!(rig.Step().keys.buttons & kTabs), "no tab while it is closed");
    rig.grip[side] = 0.f;
    int frames = 0;
    bool over = false;
    for (int i = 0; i < 60; ++i) {
        const auto keys = rig.Step().keys;
        Check(!(keys.buttons & ~button), "only its own tab");
        Check(!(keys.buttons && over), "one press");
        frames += keys.buttons != 0;
        over |= frames && !keys.buttons;
    }
    return frames;
}

void Tabs() {
    for (const std::size_t side : {std::size_t{0}, std::size_t{1}}) {
        Rig rig;
        rig.Step();
        Check(Tab(rig, side, 120) == 15, "a short squeeze presses the tab for 150 ms");
        Check(Tab(rig, side, 390) == 15, "up to 400 ms");
        Check(!Tab(rig, side, 600), "a long one only held the map");
        rig.at[side].reset();
        Check(Tab(rig, side, 120) == 15, "a tab needs no hand in sight");
    }
}

void Elsewhere() {
    Rig rig;
    rig.map = false;
    rig.Step();
    rig.grip = {1.f, 1.f};
    auto pad = rig.Step();
    Check(pad.keys.buttons == kTabs, "in another menu the grips are its buttons at once");
    rig.Move(0, {-.2f, 0, 0}), rig.Move(1, {.2f, .1f, 0});
    pad = rig.Step();
    Check(pad.keys == core::PadKeys{kTabs, 0, 0} && pad.sticks.left == core::PadStick{}, "and the hands move nothing");
    rig.map = true;
    Check(Rests(rig.Step()), "a hand that was closed as the map came neither changes its tab");
    rig.Move(1, {.2f, 0, 0});
    Check(Rests(rig.Step()), "nor takes the map");
    rig.grip = {0.f, 0.f};
    Check(Rests(rig.Step()), "until it opens");

    rig.grip[1] = 1.f;
    rig.Step();
    rig.Move(1, {.2f, 0, 0});
    Check(!Rests(rig.Step()), "then it does");
    rig.map = false;
    Check(Rests(rig.Step()), "the next page gets neither the push nor the button of a hand that had the map");
    rig.grip[1] = 0.f;
    rig.Step();
    rig.grip[1] = 1.f;
    Check(rig.Step().keys.buttons == core::kPadRightShoulder, "and a new squeeze there is its button again");
}

void Ends() {
    for (const auto button : {core::kPadA, core::kPadB, core::kPadStart}) {
        Rig rig;
        rig.Step();
        rig.grip[1] = 1.f;
        rig.Step();
        rig.Move(1, {.2f, 0, 0});
        Check(!Rests(rig.Step()), "it drags");
        rig.buttons = button;
        const auto pad = rig.Step();
        Check(pad.keys.buttons == button && pad.sticks.left == core::PadStick{}, "a button that leaves the map lets it go");
        rig.buttons = 0;
        rig.Move(1, {.2f, 0, 0});
        for (int i = 0; i < 10; ++i) Check(Rests(rig.Step()), "and it stays let go while the page still says map");
    }
    Rig rig;
    rig.Step();
    rig.grip[1] = 1.f;
    rig.Step();
    rig.Move(1, {.2f, 0, 0});
    rig.thumb = true;
    Check(rig.Step().sticks.left == core::PadStick{0, 20000}, "the thumb on the stick wins");
    rig.thumb = false;
    Check(rig.Step().sticks.left.x < 0, "and gives it back");
    const auto kept = rig.at[1];
    rig.at[1].reset();
    Check(Rests(rig.Step()), "a hand out of sight stops the map");
    rig.at[1] = kept;
    Check(!Rests(rig.Step()), "and goes on when it is back");
    rig.grip[1].reset();
    Check(Rests(rig.Step()), "a missing grip stops the drag");
}

void InterruptedGrip() {
    for (const std::size_t side : {std::size_t{0}, std::size_t{1}}) {
        for (bool leave : {false, true}) {
            Rig rig;
            rig.Step();
            rig.grip[side] = 1.f;
            rig.Step();
            rig.Move(side, {.1f, 0, 0});
            Check(rig.Step().sticks.left.x < 0, "first drag");
            rig.grip[side].reset();
            Check(Rests(rig.Step()), "missing binding stops motion");
            rig.map = !leave;
            rig.grip[side] = 1.f;
            Check(Rests(rig.Step()), "a grip owned by the map cannot press a button on another page");
            rig.Move(side, {.08f, 0, 0});
            Check(Rests(rig.Step()), "reconnecting closed cannot start a second drag");
            rig.grip[side] = 0.f;
            Check(Rests(rig.Step()), "opening after reconnection cannot change tabs");
            rig.map = true;
            rig.Step();
            Check(Tab(rig, side, 120) == 15, "a new press can change tabs");
        }
        for (float invalid : {-1.f, 1.1f, std::numeric_limits<float>::quiet_NaN()}) {
            Rig rig;
            rig.Step();
            rig.grip[side] = 1.f;
            rig.Step();
            rig.grip[side] = invalid;
            Check(Rests(rig.Step()), "an invalid sample is neither a release nor a tab");
            rig.grip[side] = 0.f;
            Check(Rests(rig.Step()), "the interrupted tap stays cancelled");
        }
    }
}

void MovedOnRelease() {
    Rig rig;
    rig.Step();
    rig.grip[1] = 1.f;
    rig.Step();
    rig.Move(1, {.08f, 0, 0});
    rig.grip[1] = 0.f;
    Check(Rests(rig.Step()), "a fast swipe ending on the release sample is not a tab tap");
    Check(Tab(rig, 1, 120) == 15, "a stationary tap after the swipe still works");
}

}  // namespace

int main() {
    OneHand();
    Trembles();
    WhereHeLooks();
    TwoHands();
    CarryAndTurn();
    Tabs();
    Elsewhere();
    Ends();
    InterruptedGrip();
    MovedOnRelease();
    std::puts("closed hands drag and zoom the map, and a short squeeze changes the tab");
}
