// The right hand beside the head turns its stick into the D-pad and asks for the scanner as it comes. The left one shows the game's
// interface with Grip, and has the D-pad there in menus. Away from the head the sticks are left as they were, and a stick never
// walks, turns or presses by mistake on its way from one meaning to the other.
#include "core/ear_pad.h"

#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>

namespace {

using core::Pose;
using core::Vec3;

void Check(bool ok, const std::string& what) {
    if (ok) return;
    std::fprintf(stderr, "ear pad: %s\n", what.c_str());
    std::exit(1);
}

constexpr Pose kHead{{}, {0.3f, 1.7f, -0.2f}};
constexpr Vec3 kLeftEar{-0.14f, -0.04f, 0.07f}, kRightEar{0.14f, -0.04f, 0.07f};  // a grip that holds a controller at the ear
constexpr Vec3 kLeftRest{-0.2f, -0.5f, -0.2f}, kRightRest{0.2f, -0.5f, -0.2f};    // at the hip, where a walk and a turn are made

Pose Grip(Vec3 beside_the_head) { return {{}, kHead.position + beside_the_head}; }
std::int16_t Axis(float travel) { return static_cast<std::int16_t>(std::lround(travel * 32767)); }
int Bits(const core::PadSample& pad) { return std::popcount(static_cast<unsigned>(pad.keys.buttons & 0xF)); }

// One frame of the session: the head, both grips, and what the sticks say.
struct Rig {
    core::EarPad ears;
    std::optional<Pose> head = kHead;
    std::array<std::optional<Pose>, 2> hands{Grip(kLeftRest), Grip(kRightRest)};
    core::PadKeys keys{};
    std::uint64_t now = 1;
    bool map = false, list = false;
    bool world = false;  // a menu, where the left hand has the D-pad at its ear as well
    std::optional<float> squeeze{};

    core::PadSample Step(float lx, float ly, float rx, float ry) {
        core::PadSample pad{now, {{Axis(lx), Axis(ly)}, {Axis(rx), Axis(ry)}}, keys};
        ears.Update(head, hands, pad, map ? core::MenuStick::TerminalMap : list ? core::MenuStick::List : core::MenuStick::Analog, world, squeeze);
        return pad;
    }
    int Pressed(float lx, float ly, float rx = 0, float ry = 0) { return Step(lx, ly, rx, ry).keys.buttons & 0xF; }
    // Whether a hand there is at the ear, found by moving it with the stick at rest and then pushing the stick up.
    bool Near(Vec3 left_hand) {
        hands[0] = Grip(left_hand);
        Step(0, 0, 0, 0);
        const bool pressed = Pressed(0, 1) == core::kPadUp;
        Step(0, 0, 0, 0);
        return pressed;
    }
};

void TerminalWheel() {
    const auto open = [](Rig& rig) {
        rig.map = true;
        rig.hands[0] = Grip(kLeftEar);
        rig.Step(0, 0, 0, 0);
        Check(rig.Pressed(-1, 0) == core::kPadLeft, "a new press beside the ear opens the wheel");
        rig.hands[0] = Grip(kLeftRest);
        const auto lowered = rig.Step(0, 1, 0, 0);
        Check(!lowered.keys.buttons && lowered.sticks.left == core::PadStick{}, "lowering a pushed stick waits for rest");
        rig.Step(0, 0, 0, 0);
        rig.ears.TakeTicks();
        const auto next = rig.Step(0, 1, .4f, .7f);
        Check(next.keys.buttons == core::kPadUp && next.sticks.left == core::PadStick{} &&
              next.sticks.right == core::PadStick{Axis(.4f), Axis(.7f)}, "the wheel moves at the hip without panning the map");
        Check(rig.ears.TakeTicks()[0] == core::EarTick::Press, "a waist-level direction clicks once");
    };
    for (const auto done : {core::kPadA, core::kPadB, core::kPadStart}) {
        Rig rig;
        open(rig);
        rig.keys.buttons = done;
        const auto quit = rig.Step(0, 1, 0, 0);
        Check(quit.keys.buttons == done && quit.sticks.left == core::PadStick{}, "confirm or cancel without leaking a push");
        rig.keys = {};
        Check(rig.Step(0, 1, 0, 0).sticks.left == core::PadStick{}, "a held direction must first go neutral");
        rig.Step(0, 0, 0, 0);
        Check(rig.Step(0, 1, 0, 0).sticks.left.y == Axis(1), "then a new push pans the map again");
    }
    for (int ending : {0, 1, 2}) {
        Rig rig;
        open(rig);
        if (ending == 0) rig.map = false;
        if (ending == 1) rig.head.reset();
        if (ending == 2) rig.hands[0].reset();
        const auto lost = rig.Step(0, 1, 0, 0);
        Check(!lost.keys.buttons && lost.sticks.left == core::PadStick{}, "page change or tracking loss releases the wheel");
        rig.head = kHead;
        rig.hands[0] = Grip(kLeftRest);
        rig.map = true;
        rig.Step(0, 0, 0, 0);
        Check(rig.Step(0, 1, 0, 0).sticks.left.y == Axis(1), "a returning map has no old wheel");
    }
    Rig rig;
    rig.map = true;
    Check(rig.Step(-1, 0, 0, 0).sticks.left.x == Axis(-1), "a stick at the hip just pans a fresh map");
    rig.hands[0] = Grip(kLeftEar);
    rig.Step(0, 0, 0, 0);
    rig.Step(1, 0, 0, 0);
    rig.Step(0, 0, 0, 0);
    rig.hands[0] = Grip(kLeftRest);
    rig.Step(0, 0, 0, 0);
    Check(rig.Step(0, 1, 0, 0).sticks.left.y == Axis(1), "other directions do not open a wheel");
}

void RightEarWheel() {
    for (auto done : {core::kPadA, core::kPadB, core::kPadStart}) for (bool right : {true, false}) {
        Rig r;
        r.map = true;
        r.hands[right] = Grip(right ? kRightEar : kLeftEar);
        const auto push = [&] { return r.Step(right ? 0.f : -1.f, 0, right ? -1.f : 0.f, 0); };
        r.Step(0, 0, 0, 0);
        Check(Bits(push()) && r.ears.on_wheel(), "either ear can open the wheel");
        r.keys.buttons = done;
        Check(push().keys.buttons == done && !r.ears.on_wheel(), "closing the wheel ends the arrow at either ear");
        r.keys = {};
        Check(!Bits(push()) && !r.ears.on_wheel(), "holding the closing arrow cannot reopen the wheel");
        r.Step(0, 0, 0, 0);
        Check(Bits(push()) && r.ears.on_wheel(), "a new press can open it again");
    }
    for (bool together : {false, true}) for (const float pan : {0.f, 1.f}) {
        Rig rig;
        rig.map = true;
        rig.hands[1] = Grip(kRightEar);
        rig.Step(0, 0, 0, 0);
        const auto before = rig.Step(0, pan, 0, 0);
        Check(before.sticks.left.y == Axis(pan) && !Bits(before), "the right ear alone never takes a pan");
        const auto open = rig.Step(0, pan, -1, 0);
        Check(open.keys.buttons == core::kPadLeft && open.sticks.left == core::PadStick{} &&
              open.sticks.right == core::PadStick{}, "opening from the right ear sends only Left");
        if (together) {
            const auto overlap = rig.Step(0, 1, -1, 0);
            Check(overlap.keys.buttons == core::kPadLeft && overlap.sticks.left == core::PadStick{},
                  "a second thumb cannot add Up to an opening Left");
        }
        rig.hands[1] = Grip(kRightRest);
        const auto lowered = rig.Step(0, together ? 1.f : pan, 0, 0);
        Check(!Bits(lowered) && lowered.sticks.left == core::PadStick{}, "a pan cannot select a wheel entry");
        rig.Step(0, 0, 0, 0);
        const auto next = rig.Step(0, -1, .4f, .7f);
        Check(next.keys.buttons == core::kPadDown && next.sticks.left == core::PadStick{} &&
              next.sticks.right == core::PadStick{Axis(.4f), Axis(.7f)}, "the left stick turns a wheel opened at the right ear");
    }
    Rig swap;
    swap.map = true;
    swap.hands[1] = Grip(kRightEar);
    swap.Step(0, 0, 0, 0);
    swap.Step(0, 0, -1, 0);
    const auto up = swap.Step(0, 1, 0, 0);
    Check(up.keys.buttons == core::kPadUp && up.sticks.left == core::PadStick{},
          "a fresh left push works in the frame that the right thumb lets go");

    Rig route;
    route.hands[1] = Grip(kRightEar);
    const auto step = [&](float x) {
        core::PadSample pad{route.now++, {{0, Axis(.5f)}, {Axis(x), 0}}, {}};
        route.ears.Update(route.head, route.hands, pad, core::MenuStick::RouteMap, false);
        return pad;
    };
    step(0);
    const auto option = step(-1);
    Check(option.keys.buttons == core::kPadLeft && option.sticks.left.y == Axis(.5f) && !route.ears.on_wheel(),
          "the route map keeps both its option and its cursor without a wheel");
}

void WatchWheel() {
    // Grip rotated 90 degrees about Y. The back of the watch faces the head.
    const Pose watch{{0, .70710678f, 0, .70710678f}, kHead.position + Vec3{-.09f, 0, -.42f}};
    Rig rig;
    rig.hands[0] = watch;
    rig.Step(0, 0, 0, 0);
    Check(rig.Step(-1, 0, 0, 0).sticks.left.x == Axis(-1), "reading the wrist never takes a walking stick");
    rig.map = true;
    Check(!rig.Pressed(-1, 0), "a push carried into the map cannot open a wheel");
    rig.Step(0, 0, 0, 0);
    const auto left = rig.Step(-1, 0, .4f, .7f);
    Check(left.keys.buttons == core::kPadLeft && left.sticks.left == core::PadStick{} &&
          left.sticks.right == core::PadStick{Axis(.4f), Axis(.7f)}, "left at the watch requests the wheel without panning");
    Check(rig.Pressed(-1, 0) == core::kPadLeft, "the game can still sample the press on a later frame");
    rig.Step(0, 0, 0, 0);
    rig.hands[0] = Grip(kLeftRest);
    Check(rig.Pressed(0, -1) == core::kPadDown, "the wheel takes directions at the hip");
    rig.keys.buttons = core::kPadB;
    Check(rig.Step(0, -1, 0, 0).sticks.left == core::PadStick{}, "a direction held on cancel cannot pan");
    rig.keys = {};
    rig.Step(0, 0, 0, 0);
    Check(rig.Step(-1, 0, 0, 0).sticks.left.x == Axis(-1), "a new push pans the map with the hand down");
    rig.hands[0] = watch;
    Check(!rig.Pressed(-1, 0), "raising the wrist in the middle of a pan never opens the wheel");
    rig.Step(0, 0, 0, 0);
    Check(!rig.Pressed(0, 1), "only left at the watch can start a wheel");
    rig.Step(0, 0, 0, 0);
    rig.hands[0] = Grip(kLeftRest);
    Check(rig.Step(0, 1, 0, 0).sticks.left.y == Axis(1), "no wheel after another direction");

    Rig pan;
    pan.map = true;
    pan.hands[0] = watch;
    pan.Step(0, 0, 0, 0);
    const auto small = pan.Step(.1f, .4f, 0, 0);
    Check(small.sticks.left == core::PadStick{Axis(.1f), Axis(.4f)} && !Bits(small),
          "a shallow pan up still works when the wrist faces the reader");
    const auto scroll = pan.Step(-.8f, 0, 0, 0);
    Check(scroll.sticks.left.x == Axis(-.8f) && !Bits(scroll), "rotating that same pan left keeps it a pan");
    pan.Step(0, 0, 0, 0);
    Check(pan.Pressed(-.8f, 0) == core::kPadLeft, "a new left push still opens the wheel at the watch");

    pan.hands[0] = Grip(kLeftRest);
    pan.Step(0, 0, 0, 0);
    Check(pan.Pressed(0, .8f) == core::kPadUp, "the map wheel stays at the hip before losing the controller");
    pan.hands[0].reset();
    pan.Step(0, 0, 0, 0);  // PadSticksFromFrame zeros the stick when its grip pose is lost
    pan.hands[0] = Grip(kLeftRest);
    const auto restored = pan.Step(0, .8f, 0, 0);
    Check(restored.sticks.left == core::PadStick{} && !Bits(restored), "tracking loss does not turn a held wheel direction into a pan");
    pan.Step(0, 0, 0, 0);
    Check(pan.Step(0, .8f, 0, 0).sticks.left.y == Axis(.8f), "a genuinely centred stick can pan again");
}

void MapExit() {
    Rig rig;
    rig.map = true;
    rig.Step(0, 0, 0, 0);
    rig.keys.buttons = core::kPadB;
    auto close = rig.Step(.5f, 0, 0, 0);
    Check(close.sticks.left.x == Axis(.5f) && close.keys.buttons == core::kPadB, "cancel and pan still reach the map");
    rig.map = false;
    rig.keys.buttons = core::kPadX;
    auto back = rig.Step(.5f, 0, .7f, -.2f);
    Check(back.sticks.left == core::PadStick{} && back.sticks.right == core::PadStick{Axis(.7f), Axis(-.2f)}
          && back.keys.buttons == core::kPadX, "only the old map pan is withheld");
    rig.keys = {};
    rig.map = true;
    Check(rig.Step(0, 1, 0, 0).sticks.left.y == Axis(1), "reopening the map keeps the native pan");
    rig.Step(0, 0, 0, 0);
    rig.map = false;
    Check(rig.Step(0, -1, 0, 0).sticks.left.y == Axis(-1), "centering on the map allows an immediate new walk");
    rig.map = true;
    rig.Step(.6f, 0, 0, 0);
    rig.map = false;
    rig.list = true;
    Check(!rig.Pressed(.6f, 0), "a held pan does not select a row");
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(.8f, 0) == core::kPadRight, "a new list press still works");
}

void ClosePan() {
    Rig rig;
    rig.map = true;
    rig.Step(0, .4f, 0, 0);
    rig.keys = {core::kPadStart | core::kPadX, 23, 17};
    const auto close = rig.Step(0, .4f, .42f, -.2f);
    Check(close.sticks.left == core::PadStick{} && close.sticks.right == core::PadStick{Axis(.42f), Axis(-.2f)}
          && close.keys == rig.keys, "Start closes only the pan and preserves unrelated controls");
    rig.keys = {};
    rig.hands[0].reset();
    rig.Step(0, 0, 0, 0);
    rig.hands[0] = Grip(kLeftRest);
    Check(rig.Step(0, .4f, 0, 0).sticks.left == core::PadStick{}, "synthetic rest cannot restore the old pan");
    rig.Step(0, 0, 0, 0);
    Check(rig.Step(0, .4f, 0, 0).sticks.left.y == Axis(.4f), "a map still open accepts a fresh pan");
}

// This is a D-pad on a settled list, even when the thumb stays on a worn stick.
// See action_sync.cpp and body_step.h: 0.25 is still at rest with the thumb on top.
void ListWithRestingThumb() {
    Rig rig;
    rig.list = true;
    const auto enter = rig.Step(.22f, 0, 0, 0);
    Check(!Bits(enter) && enter.sticks.left == core::PadStick{}, "a resting thumb does not navigate on entry");
    rig.Step(.22f, 0, 0, 0);
    Check(rig.Pressed(1, 0) == core::kPadRight, "a fresh push works after entering the list with a resting thumb");
    rig.keys.buttons = core::kPadB;
    rig.Step(1, 0, 0, 0);
    rig.keys = {};
    rig.Step(.22f, 0, 0, 0);
    Check(rig.Pressed(0, -1) == core::kPadDown, "a new direction works on another list after B and D-pad release");
}

// Release a D-pad option while lowering the hand from the ear on the route map.
void LowerMapHand() {
    Rig rig;
    const auto step = [&](float x) {
        core::PadSample pad{rig.now++, {{Axis(x), 0}, {0, Axis(.6f)}}, rig.keys};
        rig.ears.Update(rig.head, rig.hands, pad, core::MenuStick::RouteMap, false);
        return pad;
    };
    rig.hands[0] = Grip(kLeftEar);
    step(0);
    const auto right = step(1);
    Check(right.keys.buttons == core::kPadRight && right.sticks.left == core::PadStick{}, "an option takes the D-pad");
    rig.hands[0] = Grip(kLeftRest);
    for (float x : {.22f, .8f}) {
        const auto out = step(x);
        Check(!Bits(out) && out.sticks.left == core::PadStick{} && out.sticks.right.y == Axis(.6f),
              "a partly released option cannot pan when the hand comes down");
    }
    step(0);
    Check(step(.5f).sticks.left.x == Axis(.5f), "a new pan works at the hip");
}

void Lists() {
    Rig rig;
    rig.list = true;
    rig.Step(0, 0, 0, 0);
    const auto down = rig.Step(0, -1, 1, 0);
    Check(down.keys.buttons == core::kPadDown && down.sticks.left == core::PadStick{} &&
          down.sticks.right.x == Axis(1), "a list takes one D-pad direction without the ear");
    rig.list = false;
    const auto closed = rig.Step(0, -1, 0, 0);
    Check(!closed.keys.buttons && closed.sticks.left == core::PadStick{}, "a closing list cannot start walking");
    rig.Step(0, 0, 0, 0);
    rig.Step(1, 0, 0, 0);
    rig.list = true;
    Check(!rig.Pressed(1, 0), "walking into a list cannot select a row");
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(1, 0) == core::kPadRight, "a new push selects a direction");
    rig.hands[0].reset();
    Check(!rig.Pressed(1, 0), "no direction after tracking loss");
    rig.hands[0] = Grip(kLeftRest);
    Check(!rig.Pressed(1, 0), "a returning hand must first let go");
}

void SceneThumbs() {
    for (bool left : {false, true}) {
        Rig rig;
        rig.hands = {Grip(kLeftEar), Grip(kRightEar)};
        const auto step = [&](float l, float r) {
            core::PadSample pad{rig.now++, {{0, Axis(l)}, {0, Axis(r)}}, {}};
            rig.ears.Update(rig.head, rig.hands, pad, core::MenuStick::Other, false);
            return pad;
        };
        step(0, 0);
        const auto first = left ? core::kPadUp : core::kPadDown;
        const auto next = left ? core::kPadDown : core::kPadUp;
        Check(step(left ? 1.f : 0.f, left ? 0.f : -1.f).keys.buttons == first, "one thumb answers first");
        Check(step(1, -1).keys.buttons == first, "never send two opposing answers from the ears");
        Check(!Bits(step(left ? 0.f : 1.f, left ? -1.f : 0.f)), "the second held thumb cannot answer by itself");
        step(0, 0);
        Check(step(left ? 0.f : 1.f, left ? -1.f : 0.f).keys.buttons == next, "the other thumb can answer after rest");
        rig.hands[left ? 0 : 1] = Grip(left ? kLeftRest : kRightRest);
        step(0, 0);  // Lower the other hand with its stick centered.
        const auto both = step(1, -1);
        const auto stick = left ? both.sticks.left : both.sticks.right;
        Check(both.keys.buttons == next && stick.y == Axis(left ? 1.f : -1.f), "a thumb away from the ear stays analog");
    }
}

void ListThumbs() {
    Rig rig;
    rig.list = true;
    rig.hands[1] = Grip(kRightEar);
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(0, 0, 1, 0) == core::kPadRight, "the right ear can choose a list option");
    const auto both = rig.Step(-1, 0, 1, 0);
    Check(both.keys.buttons == core::kPadRight && both.sticks.left == core::PadStick{} && both.sticks.right == core::PadStick{},
          "a held list direction at the right ear excludes the opposite direction at the hip");
    Check(!rig.Pressed(-1, 0), "a blocked thumb must rest before it can move the list");
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(0, -1, 1, 0) == core::kPadDown, "a simultaneous push gives the list to the left thumb");
    Check(rig.Pressed(0, -1, 0, 1) == core::kPadDown, "the right thumb cannot add a second arrow");
    rig.Step(0, 0, 0, 0);
    rig.Step(0, 0, 1, 0);
    Check(rig.Pressed(-1, 0) == core::kPadLeft, "a fresh left push works as the right thumb releases");
    rig.hands[1] = Grip(kRightRest);
    rig.Step(0, 0, 0, 0);
    const auto free = rig.Step(0, 1, .4f, .7f);
    Check(free.keys.buttons == core::kPadUp && free.sticks.right == core::PadStick{Axis(.4f), Axis(.7f)},
          "the ordinary right stick stays analog while navigating");

    rig.hands[1] = Grip(kRightEar);
    rig.hands[0].reset();
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(0, 0, 0, 1) == core::kPadUp, "the right ear works even if the left hand is missing");
    core::PadSample changing{rig.now++, {{}, {0, Axis(1)}}, {}};
    rig.ears.Update(rig.head, rig.hands, changing, core::MenuStick::Changing, false);
    Check(!Bits(changing) && changing.sticks.right == core::PadStick{}, "a page transition ends the right arrow");
    Check(!rig.Pressed(0, 0, 0, 1), "the next list needs a fresh push at the ear");
}

void ListEdges() {
    for (const auto action : {core::kPadA, core::kPadB, core::kPadStart}) {
        Rig right;
        right.list = true;
        right.hands[1] = Grip(kRightEar);
        right.Step(0, 0, 0, 0);
        Check(right.Pressed(0, 0, 0, -1) == core::kPadDown, "the right ear moves down the list");
        right.keys = {action, 47, 75};
        Check(right.Step(0, 0, 0, -1).keys == right.keys, "confirm or cancel ends the right arrow too");
        right.keys = {};
        Check(!right.Pressed(0, 0, 0, -1), "the stale list cannot repeat the right arrow");
        right.list = false;
        right.map = true;
        Check(!right.Pressed(0, 0, -1, 0) && !right.ears.on_wheel(), "the held thumb cannot open the map wheel");
        right.Step(0, 0, 0, 0);
        Check(right.Pressed(0, 0, -1, 0) == core::kPadLeft && right.ears.on_wheel(), "a new press can open the wheel");

        Rig rig;
        rig.list = true;
        rig.Step(0, 0, 0, 0);
        Check(rig.Pressed(.6f, -.7f) == core::kPadDown && rig.Pressed(.7f, -.6f) == core::kPadDown,
              "a list diagonal stays on one axis at the hip");
        rig.hands[0] = Grip(kLeftEar);
        Check(rig.Pressed(.7f, -.6f) == core::kPadDown, "raising a navigating hand keeps the same list direction");
        rig.hands[0] = Grip(kLeftRest);
        rig.keys = {action, 47, 75};
        for (const float travel : {.25f, .8f}) {
            const auto choose = rig.Step(travel, 0, .4f, -.5f);
            Check(choose.keys == rig.keys && choose.sticks.left == core::PadStick{} &&
                  choose.sticks.right == core::PadStick{Axis(.4f), Axis(-.5f)}, "selection passes only the other controls");
        }
        rig.keys = {};
        rig.list = false;
        rig.map = true;
        Check(rig.Step(.25f, 0, 0, 0).sticks.left == core::PadStick{}, "a released arrow cannot turn into a shallow pan");
        Check(rig.Step(0, 1, 0, 0).sticks.left == core::PadStick{}, "neutral must be real before changing meaning");
        rig.Step(0, 0, 0, 0);
        Check(rig.Step(0, 1, 0, 0).sticks.left.y == Axis(1), "a fresh pan works");
    }
}

void Away() {
    Rig rig;
    rig.keys = {core::kPadA | core::kPadLeftShoulder, 255, 7};
    const auto pad = rig.Step(0.3f, 1, 1, -0.5f);
    Check(pad.sticks.left == core::PadStick{Axis(0.3f), 32767} && pad.sticks.right == core::PadStick{32767, Axis(-0.5f)},
          "away from the ear both sticks go on as they were: the walk and the turn");
    Check((pad.keys.buttons & 0xF) == 0, "away from the ear no D-pad is pressed, whatever the sticks do");
    Check(pad.keys == core::PadKeys{core::kPadA | core::kPadLeftShoulder, 255, 7}, "and no other key is touched");
    for (const float turn : {-1.0f, 1.0f}) {
        Check(rig.Pressed(0, 0, turn, 0) == 0 && rig.Step(0, 0, turn, 0).sticks.right.x == Axis(turn), "a turn is a turn");
    }
}

void EachDirection() {
    Rig rig;
    rig.hands[0] = Grip(kLeftEar);
    rig.Step(0, 0, 0, 0);
    struct Push { float x, y; int button; };
    const Push pushes[]{{0, 1, core::kPadUp}, {0, -1, core::kPadDown}, {-1, 0, core::kPadLeft}, {1, 0, core::kPadRight}};
    for (const Push push : pushes) {
        const auto pad = rig.Step(push.x, push.y, 0.5f, 0.5f);
        Check((pad.keys.buttons & 0xF) == push.button, "the stick at the ear presses its own direction: " + std::to_string(push.button));
        Check(pad.sticks.left == core::PadStick{}, "and no longer walks");
        Check(pad.sticks.right == core::PadStick{Axis(0.5f), Axis(0.5f)}, "while the other hand's stick is its own");
        rig.Step(0, 0, 0, 0);
    }
    Check(rig.Pressed(0, 0) == 0, "a stick at rest presses nothing");
}

void EachHandAtItsOwnSide() {
    Rig rig;
    rig.hands[0] = Grip(kRightEar);
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(-1, 0) == 0, "the left hand at the right ear presses no D-pad");
    rig.hands[0] = Grip(kLeftRest);
    rig.Step(0, 0, 0, 0);

    rig.hands[1] = Grip(kLeftEar);
    rig.Step(0, 0, 0, 0);
    Check(!rig.ears.TakeScan() && (rig.Step(0, 0, 0, 1).keys.buttons & 0xF) == 0, "the right hand at the left ear does nothing");
    rig.hands[1] = Grip(kRightRest);
    rig.Step(0, 0, 0, 0);
    rig.ears.TakeScan();

    rig.hands[1] = Grip(kRightEar);
    rig.Step(0, 0, 0, 0);
    Check(rig.ears.TakeScan(), "the right hand at the right side of the head asks for the scanner");
    Check(!rig.ears.TakeScan(), "once");
    rig.Step(0, 0, 0, 0);
    Check(!rig.ears.TakeScan(), "and not again while it stays");
    const auto pad = rig.Step(1, 1, 0, 1);
    Check((pad.keys.buttons & 0xF) == core::kPadUp && pad.sticks.right == core::PadStick{}, "its stick is the D-pad there and turns nothing");
    Check(pad.sticks.left == core::PadStick{32767, 32767}, "and the left one still walks");
    Check(rig.ears.TakeTicks()[1] == core::EarTick::Press, "each direction clicks in the hand that presses it");
    Check((rig.Step(1, 1, -1, 0).keys.buttons & 0xF) == core::kPadLeft && !rig.ears.TakeScan(), "with no other scan");
    rig.hands[1] = Grip(kRightRest);
    rig.Step(0, 0, 0, 0);
    rig.hands[1] = Grip(kRightEar);
    rig.Step(0, 0, 0, 0);
    Check(rig.ears.TakeScan(), "brought there again it asks again");
}

void ScanOnlyByComing() {
    Rig rig;
    rig.hands[1] = Grip(kRightEar);
    rig.Step(0, 0, 0, 0);
    Check(!rig.ears.TakeScan(), "a right hand found at the head, as when the headset comes back, has not come there: no scan");
    rig.hands[1].reset();
    rig.Step(0, 0, 0, 0);
    rig.hands[1] = Grip(kRightEar);
    rig.Step(0, 0, 0, 0);
    Check(!rig.ears.TakeScan(), "nor one whose tracking comes back while it is there");
    rig.hands[1] = Grip(kRightRest);
    rig.Step(0, 0, 0, 0);
    rig.hands[1] = Grip(kRightEar);
    rig.Step(0, 0, 0, 0);
    Check(rig.ears.TakeScan(), "one seen away first and brought there scans");
}

void Hysteresis() {
    Rig rig;
    const auto out = [](float metres) { return Vec3{kLeftEar.x - metres, kLeftEar.y, kLeftEar.z}; };  // from the ear, away from the head
    Check(!rig.Near(out(0.30f)) && !rig.Near(out(0.12f)), "a hand 12 cm from the ear is not there yet");
    Check(rig.Near(out(0.09f)), "inside 10 cm it is");
    Check(rig.Near(out(0.12f)) && rig.Near(out(0.135f)), "and it stays until it is farther than 14 cm");
    Check(!rig.Near(out(0.15f)), "past it, it is gone");
    Check(!rig.Near(out(0.12f)), "and it does not come back at 12 cm");
    Check(rig.Near({kLeftEar.x + 0.09f, kLeftEar.y, kLeftEar.z}) && rig.Near({kLeftEar.x, kLeftEar.y + 0.09f, kLeftEar.z}) &&
          rig.Near({kLeftEar.x, kLeftEar.y, kLeftEar.z + 0.09f}) && !rig.Near({0, 0, -0.1f}),
          "the spot is round, around the ear, and the middle of the face is not it");
}

void Leaving() {
    Rig rig;
    rig.hands[0] = Grip(kLeftEar);
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(0, 1) == core::kPadUp, "up is held at the ear");
    rig.hands[0] = Grip(kLeftRest);
    auto pad = rig.Step(0, 1, 0, 0);
    Check((pad.keys.buttons & 0xF) == 0, "leaving the ear lets go of the D-pad at once");
    Check(pad.sticks.left == core::PadStick{}, "and does not walk with a stick that was pressing");
    pad = rig.Step(0, 0.5f, 0, 0);
    Check(pad.sticks.left == core::PadStick{}, "not before the stick has been at rest");
    pad = rig.Step(0, 0.1f, 0, 0);
    Check(pad.sticks.left == core::PadStick{0, Axis(0.1f)} && Bits(pad) == 0, "then the stick is the walk's again");
    Check(rig.Step(0, 1, 0, 0).sticks.left == core::PadStick{0, 32767}, "and walks");

    rig.hands[1] = Grip(kRightEar);
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(0, 0, 1, 0) == core::kPadRight, "the right hand at its own ear presses the D-pad too");
    rig.hands[1] = Grip(kRightRest);
    pad = rig.Step(0, 0, 1, 0);
    Check(Bits(pad) == 0 && pad.sticks.right == core::PadStick{}, "leaving the ear with the stick to the side turns nothing");
    rig.Step(0, 0, 0, 0);
    Check(rig.Step(0, 0, 1, 0).sticks.right == core::PadStick{32767, 0}, "a new push turns");
}

void Entering() {
    Rig rig;
    Check(rig.Step(0, 1, 0, 0).sticks.left == core::PadStick{0, 32767}, "walking");
    rig.hands[0] = Grip(kLeftEar);
    auto pad = rig.Step(0, 1, 0, 0);
    Check(Bits(pad) == 0 && pad.sticks.left == core::PadStick{}, "a hand that goes up to the ear with its stick pushed presses no D-pad");
    Check(Bits(rig.Step(0, 0.9f, 0, 0)) == 0, "and none while the stick is still pushed");
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(0, 1) == core::kPadUp, "a push after the rest presses");

    rig.hands[1] = Grip(kRightEar);
    pad = rig.Step(0, 0, 1, 0);
    Check(Bits(pad) == 0 && pad.sticks.right == core::PadStick{}, "a turn that goes on while the hand rises to the ear presses nothing either");
}

void Diagonals() {
    Rig rig;
    rig.hands[0] = Grip(kLeftEar);
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(0.75f, 0.65f) == core::kPadRight && rig.Pressed(0.65f, 0.75f) == core::kPadRight,
          "a diagonal presses one direction, the one it leans to most, and keeps it a little past the middle");
    Check(rig.Pressed(0.5f, 0.9f) == core::kPadUp && rig.Pressed(0.65f, 0.75f) == core::kPadUp,
          "until the other is clearly stronger, and then that one is kept");
    Check(rig.Pressed(0.9f, 0.5f) == core::kPadRight && rig.Pressed(0.75f, 0.9f) == core::kPadRight, "and back");
    rig.Step(0, 0, 0, 0);
    for (int degrees = 0; degrees < 720; degrees += 3) {
        const float angle = static_cast<float>(degrees) * 3.14159265f / 180;
        const auto pad = rig.Step(std::cos(angle), std::sin(angle), 0, 0);
        Check(Bits(pad) == 1, "at full travel and all the way round exactly one direction is pressed, at " + std::to_string(degrees));
    }
    int changes = 0, last = 0;
    for (int step = 0; step <= 200; ++step) {  // a thumb that shakes across the diagonal
        const float tremble = 0.04f * ((step % 4 < 2) ? 1 : -1);
        const int now = rig.Pressed(0.7f + tremble, 0.7f - tremble);
        changes += now != last;
        last = now;
    }
    Check(changes <= 1, "a shaking thumb on the diagonal changes the direction at most once, not " + std::to_string(changes));
}

void Travel() {
    Rig rig;
    rig.hands[0] = Grip(kLeftEar);
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(0, 0.55f) == 0 && rig.Pressed(0.4f, 0.4f) == 0, "a light push does not press");
    Check(rig.Pressed(0, 0.65f) == core::kPadUp, "a firm one does");
    Check(rig.Pressed(0, 0.35f) == core::kPadUp, "and holds until the stick is nearly back");
    Check(rig.Pressed(0, 0.25f) == 0, "which lets go");
    Check(rig.Pressed(0, 0.55f) == 0, "and a second press needs a firm push again");
}

void HeadFollows() {
    Rig rig;
    rig.head = Pose{{0, 0, 0.70710678f, 0.70710678f}, kHead.position};  // the head on its side: an ear up, an ear down
    Check(!rig.Near(kLeftEar), "the spot is not where the ear was when the head was level");
    Check(rig.Near({0.04f, -0.14f, 0.07f}), "it went with the head");
}

void Lost() {
    Rig rig;
    rig.hands[0] = Grip(kLeftEar);
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(1, 0) == core::kPadRight, "right is held at the ear");
    rig.head.reset();
    auto pad = rig.Step(1, 0, 0, 0);
    Check(Bits(pad) == 0 && pad.sticks.left == core::PadStick{}, "a head that is lost lets go of the D-pad, and walks no further");
    rig.Step(0, 0, 0, 0);
    Check(rig.Step(1, 0, 0, 0).sticks.left == core::PadStick{32767, 0} && Bits(rig.Step(1, 0, 0, 0)) == 0, "with no head the stick is the walk's");
    rig.head = kHead;
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(1, 0) == core::kPadRight, "and the head back gives the ear back");
    rig.hands[0].reset();
    pad = rig.Step(1, 0, 0, 0);
    Check(Bits(pad) == 0 && pad.sticks.left == core::PadStick{}, "a hand that is lost is not at the ear, and lets go");
}

void LostStickAtEar() {
    Rig rig;
    rig.hands[0] = Grip(kLeftEar);
    rig.Step(0, 0, 0, 0);
    Check(rig.Pressed(0, 1) == core::kPadUp, "press a direction from the ear");
    rig.hands[0].reset();
    Check(Bits(rig.Step(0, 0, 0, 0)) == 0 && !rig.ears.at_left_ear(), "lost input closes the readout and releases the button");
    rig.hands[0] = Grip(kLeftRest);
    const auto recovered = rig.Step(0, 1, 0, 0);
    Check(Bits(recovered) == 0 && recovered.sticks.left == core::PadStick{}, "a lost stick never releases an owned direction into walking");
    rig.Step(0, 0, 0, 0);
    Check(rig.Step(0, 1, 0, 0).sticks.left == core::PadStick{0, 32767}, "a fresh push away from the ear walks again");
}

// The player feels the ear: once when a hand comes, once when it goes, and once for each direction pressed there.
void Ticks() {
    using core::EarTick;
    Rig rig;
    const auto left = [&] {
        const auto ticks = rig.ears.TakeTicks();
        Check(ticks[1] == EarTick::None, "the right hand, away from the ears, feels nothing");
        return ticks[0];
    };
    rig.Step(0, 0, 0, 0);
    Check(left() == EarTick::None, "away from the ear nothing is felt");
    Check(!rig.ears.at_left_ear(), "a hand down leaves the ear readout closed");
    rig.hands[0] = Grip(kLeftEar);
    rig.Step(0, 0, 0, 0);
    Check(left() == EarTick::Enter, "a hand that comes to the ear feels it");
    Check(rig.ears.at_left_ear(), "the readout does not require a direction on the D-pad");
    for (const float wobble : {0.12f, 0.02f, 0.13f}) {
        rig.hands[0] = Grip({kLeftEar.x - wobble, kLeftEar.y, kLeftEar.z});
        rig.Step(0, 0, 0, 0);
    }
    Check(left() == EarTick::None, "once, however long it stays and however it shakes");
    Check(rig.ears.at_left_ear(), "the readout stays through ordinary hand motion");
    rig.Step(0, 1, 0, 0);
    Check(left() == EarTick::Press, "a direction pressed clicks");
    rig.Step(0, 0.9f, 0, 0);
    rig.Step(0, 1, 0, 0);
    Check(left() == EarTick::None, "once, while it is held");
    rig.Step(0.9f, 0.4f, 0, 0);
    Check(left() == EarTick::Press, "another direction clicks again");
    rig.Step(0, 0, 0, 0);
    Check(left() == EarTick::None, "letting go is not felt");
    rig.Step(-1, 0, 0, 0);
    rig.Step(0, 0, 0, 0);
    rig.hands[0] = Grip(kLeftRest);
    rig.Step(0, 0, 0, 0);
    Check(left() == EarTick::Press, "of two that wait together, the stronger is given");
    Check(left() == EarTick::None, "and given once");
    rig.Step(0, 0, 0, 0);
    Check(left() == EarTick::None, "away again, nothing more");

    rig.Step(0, 1, 0, 0);
    rig.hands[0] = Grip(kLeftEar);
    rig.Step(0, 1, 0, 0);
    Check(left() == EarTick::Enter, "a hand that rises to the ear while walking feels the ear");
    rig.Step(0, 1, 0, 0);
    Check(left() == EarTick::None, "and no click, since it presses nothing");
    rig.hands[0].reset();
    rig.Step(0, 0, 0, 0);
    Check(left() == EarTick::Leave, "a hand that is lost has left the ear");
    Check(!rig.ears.at_left_ear(), "losing the hand immediately closes the readout");
    Check(core::TickOf(EarTick::Leave).amplitude < core::TickOf(EarTick::Enter).amplitude &&
              core::TickOf(EarTick::None) == core::Tick{} && core::TickOf(EarTick::Press).ms <= 25 &&
              core::TickOf(EarTick::Enter).ms <= 25, "short, light ticks, and a softer one when a hand goes");
}

// In the world the left hand at its ear goes on walking, and the right one keeps the D-pad.
void WorldWalks() {
    Rig rig;
    rig.world = true;
    Check(rig.Step(0, 1, 0, 0).sticks.left == core::PadStick{0, 32767}, "walking");
    rig.hands[0] = Grip(kLeftEar);
    for (const float grip : {0.f, 1.f, 0.f}) {
        rig.squeeze = grip;
        for (const auto& [x, y] : {std::pair{0.f, 1.f}, {1.f, 0.f}, {0.f, 0.f}, {-1.f, 0.f}}) {
            const auto pad = rig.Step(x, y, 0, 0);
            Check(!Bits(pad) && pad.sticks.left == core::PadStick{Axis(x), Axis(y)}, "a hand at the left ear walks on, and presses no arrow");
        }
    }
    rig.hands[0] = Grip(kLeftRest);
    Check(rig.Step(0, 1, 0, 0).sticks.left == core::PadStick{0, 32767}, "and so it does as it leaves");
    rig.hands[1] = Grip(kRightEar);
    rig.Step(0, 1, 0, 0);
    const auto both = rig.Step(0, 1, 0, 1);
    Check(both.keys.buttons == core::kPadUp && both.sticks.left == core::PadStick{0, 32767}, "the right hand has the arrows, and the left one walks meanwhile");

    Rig menu;
    menu.hands[0] = Grip(kLeftEar);
    menu.Step(0, 0, 0, 0);
    Check(menu.Pressed(0, 1) == core::kPadUp, "in a menu it presses the arrows");
    menu.world = true;
    const auto over = menu.Step(0, 1, 0, 0);
    Check(!Bits(over) && over.sticks.left == core::PadStick{}, "a push that pressed there does not walk once the menu is gone");
    menu.Step(0, 0, 0, 0);
    Check(menu.Step(0, 1, 0, 0).sticks.left == core::PadStick{0, 32767}, "a new one does");
}

// The game's own interface, for as long as the left hand holds its Grip at the left ear.
void Markings() {
    const auto shows = [](Rig& rig, Vec3 hand, std::optional<float> squeeze) {
        rig.hands[0] = Grip(hand);
        rig.squeeze = squeeze;
        rig.Step(0, 1, 0, 0);
        return rig.ears.marks();
    };
    const Vec3 on_the_way{-.17f, -.10f, .16f};  // where his hand closed four times on its way to the cargo, 0.12 to 0.16 m behind the eyes
    Rig rig;
    rig.world = true;
    Check(!shows(rig, kLeftEar, 0.f) && !shows(rig, kLeftEar, .5f), "a hand that only rests there shows nothing");
    rig.ears.TakeTicks();
    Check(shows(rig, kLeftEar, .7f), "Grip shows the interface at once");
    Check(rig.ears.TakeTicks()[0] == core::EarTick::Press, "with a click");
    Check(shows(rig, kLeftEar, .5f) && shows(rig, on_the_way, 1.f), "a softer hold and a hand that sways keep it");
    Check(rig.ears.TakeTicks()[0] == core::EarTick::None, "without another click");
    Check(!shows(rig, kLeftEar, .3f) && !rig.ears.has_squeeze(), "an open hand ends it");
    Check(shows(rig, kLeftEar, 1.f) && !shows(rig, kLeftRest, 1.f), "and so does one that leaves");
    Check(rig.ears.has_squeeze(), "whose squeeze still belongs to the ear, so nothing is taken with it on the way down");
    Check(!shows(rig, kLeftRest, .2f) && !rig.ears.has_squeeze(), "until it opens");
    Check(!shows(rig, kLeftRest, 1.f) && !rig.ears.has_squeeze(), "a new squeeze away from the ear is none of the ear's");
    Check(shows(rig, kLeftEar, 1.f), "a hand that comes there closed shows it too");
    Check(!shows(rig, kLeftEar, std::nullopt) && !rig.ears.has_squeeze(), "not one that holds something");
    Check(!shows(rig, kLeftEar, 1.f) && !rig.ears.has_squeeze(), "nor one of which that is not known for a moment");
    Check(!shows(rig, kLeftEar, .2f) && shows(rig, kLeftEar, 1.f), "until it has opened");

    Rig cargo;
    cargo.world = true;
    shows(cargo, kLeftEar, 0.f);
    Check(!shows(cargo, on_the_way, 1.f) && !cargo.ears.has_squeeze(), "a hand that closes behind the ear reaches for the cargo on his back");
    Check(!shows(cargo, kLeftEar, 1.f) && !cargo.ears.has_squeeze(), "also when it comes forward before the game has taken the piece");
    Check(!shows(cargo, kLeftEar, .2f) && shows(cargo, kLeftEar, 1.f), "and once it has opened the ear is as before");

    for (const bool right : {false, true}) {  // a menu, and a hand that is lost
        Rig ends;
        ends.world = true;
        Check(shows(ends, kLeftEar, 1.f), "it shows");
        if (right) ends.hands[0].reset();
        else ends.world = false;
        ends.Step(0, 0, 0, 0);
        Check(!ends.ears.marks(), "and goes with the world or the hand");
        ends.world = true;
        Check(shows(ends, kLeftEar, 1.f), "the way back shows it again");
    }
}

}  // namespace

int main() {
    TerminalWheel();
    RightEarWheel();
    WatchWheel();
    MapExit();
    ClosePan();
    Lists();
    ListWithRestingThumb();
    LowerMapHand();
    SceneThumbs();
    ListThumbs();
    ListEdges();
    Away();
    EachDirection();
    EachHandAtItsOwnSide();
    ScanOnlyByComing();
    Hysteresis();
    Leaving();
    Entering();
    Diagonals();
    Travel();
    HeadFollows();
    Lost();
    LostStickAtEar();
    Ticks();
    WorldWalks();
    Markings();
}
