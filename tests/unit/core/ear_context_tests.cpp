// The game can report the next page directly, without a button or an intervening loading screen.
#include "core/ear_pad.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <optional>

namespace {

using enum core::MenuStick;
constexpr core::PadStick kUp{0, 30000}, kLeft{-30000, 0}, kRest{0, 7200};
constexpr core::PadKeys kKeys{core::kPadX, 31, 87};

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ear context: %s\n", why);
    std::exit(1);
}

struct Rig {
    core::EarPad ears;
    std::array<std::optional<core::Pose>, 2> hands{core::Pose{{}, {-.14f, -.04f, .07f}}, core::Pose{{}, {.14f, -.04f, .07f}}};
    std::uint64_t now = 0;
    bool head_taken = true;

    core::PadSample Step(core::MenuStick page, core::PadStick left = {}, core::PadStick right = {}) {
        core::PadSample pad{now += 11, {left, right}, kKeys};
        ears.Update(core::Pose{}, hands, pad, page, head_taken && page == Analog);
        return pad;
    }
};

bool Quiet(const core::PadSample& pad) {
    return pad.keys == kKeys && pad.sticks == core::PadSticks{};
}

void DirectChanges(bool head_taken) {
    constexpr std::array pages{Other, Analog, List, TerminalMap, RouteMap, Room};
    for (auto from : pages) for (auto to : pages) for (bool right : {true, false}) {
        if (!head_taken && from != Analog && to != Analog) continue;
        if (from == to || (!right && head_taken && from == Analog)) continue;  // the left stick walks in the world
        Rig rig;
        rig.head_taken = head_taken;
        const auto press = [&](core::MenuStick page, core::PadStick stick) {
            return right ? rig.Step(page, {}, stick) : rig.Step(page, stick);
        };
        rig.Step(from);
        for (int i = 0; i < 3; ++i)
            Check(press(from, kUp).keys.buttons == (kKeys.buttons | core::kPadUp), "the current page keeps its arrow");
        rig.ears.TakeTicks();
        Check(Quiet(press(to, kUp)), "the next page cannot inherit an arrow at the ear");
        Check(Quiet(press(to, kLeft)) && !rig.ears.on_wheel(), "rotating a held stick cannot open a wheel or choose an option");
        Check(rig.ears.TakeTicks() == std::array<core::EarTick, 2>{} && !rig.ears.TakeScan(), "no new gesture at the boundary");
        Check(Quiet(rig.Step(to)), "centering is silent");
        const auto next = press(to, kLeft);
        if (!right && head_taken && to == Analog) {
            Check(next.keys == kKeys && next.sticks.left == kLeft, "the left stick walks again after rest");
        } else {
            Check(next.keys.buttons == (kKeys.buttons | core::kPadLeft) && rig.ears.on_wheel() == (to == TerminalMap),
                  "a new push works on the destination page");
        }
    }
}

void BothThumbs() {
    for (bool right : {true, false}) {
        Rig rig;
        rig.Step(Other);
        const auto press = [&](core::MenuStick page, core::PadStick first, core::PadStick second) {
            return right ? rig.Step(page, second, first) : rig.Step(page, first, second);
        };
        press(Other, kUp, {});
        Check(press(Other, kUp, kLeft).keys.buttons == (kKeys.buttons | core::kPadUp), "only the first thumb answers");
        Check(Quiet(press(TerminalMap, kUp, kLeft)), "neither thumb answers again on the map");
        Check(Quiet(press(TerminalMap, {}, kLeft)), "releasing one thumb cannot promote the other");
        press(TerminalMap, {}, kRest);
        Check(press(TerminalMap, {}, kLeft).keys.buttons == (kKeys.buttons | core::kPadLeft) && rig.ears.on_wheel(),
              "a resting thumb can start a fresh direction");
        Check(Quiet(press(List, {}, kLeft)) && !rig.ears.on_wheel(), "opening the wheel cannot move the following list");
        rig.Step(List);
        Check(press(List, {}, kLeft).keys.buttons == (kKeys.buttons | core::kPadLeft), "the list accepts a new direction");
        Check(Quiet(press(TerminalMap, {}, kLeft)) && !rig.ears.on_wheel(), "holding Left on the list cannot open the map wheel");
    }
}

void IndependentSticks() {
    Rig rig;
    rig.hands[0] = core::Pose{{}, {-.2f, -.5f, -.2f}};
    rig.Step(Other);
    rig.Step(Other, kUp, kLeft);
    const auto walk = rig.Step(Analog, kUp, kLeft);
    Check(walk.keys == kKeys && walk.sticks == core::PadSticks{kUp, {}}, "a scene release leaves the walking stick alone");
    rig.Step(Analog, kUp, kRest);
    Check(rig.Step(Other, kUp, kLeft).keys.buttons == (kKeys.buttons | core::kPadLeft),
          "the first frame of a scene accepts a fresh answer");

    Rig other;
    other.hands[1] = core::Pose{{}, {.2f, -.5f, -.2f}};
    other.Step(Other);
    other.Step(Other, kUp, kLeft);
    const auto map = other.Step(RouteMap, kUp, kLeft);
    Check(map.keys == kKeys && map.sticks == core::PadSticks{{}, kLeft}, "the ordinary right stick stays analog");
}

}  // namespace

int main() {
    DirectChanges(true);
    DirectChanges(false);
    BothThumbs();
    IndependentSticks();
}
