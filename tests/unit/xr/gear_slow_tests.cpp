// The wheel while the game is slow to name the items of a tab.
#include <string_view>

#include "gear_rig.h"

namespace {

// On 24 December 2026 the wheel went away as A was pressed, twice, while the game made 5 to 6 pairs a second and less.
void SlowGame() {
    Check(core::WheelWaits(1000, 1005) && core::WheelWaits(1900, 1000) && !core::WheelWaits(2100, 1000), "the wheel waits a second for the game");
    const auto opened = [](bool drawn = true) {
        Rig r;
        r.page.tab = core::GearTab::Weapons;
        r.page.more = false;
        r.Step();
        r.Step(1);
        r.Step();
        if (drawn) r.wheel.Drew();
        return r;
    };
    for (const int late : {20, 40, 80}) {  // frames of the headset, until the game names the items of the next tab
        Rig r = opened();
        r.raw.input.right.primary = true;
        r.mute = true;
        for (int i = 0; i < late; ++i) {
            if (i == 10) r.raw.input.right.primary = false;
            Check(!r.Step().input.right.primary && r.wheel.open() && !r.wheel.rows(), "the wheel stays while the game reads the items of a tab");
        }
        r.mute = false;
        r.Step();
        Check(r.wheel.open() && r.wheel.rows() && r.wheel.rows()->tab == core::GearTab::Tools && !r.wheel.TakeNote(), "and has them as they come");
        for (int i = 0; i < 20; ++i) r.Step();
        Check(r.wheel.open(), "with time to be drawn");
        for (int i = 0; i < 40; ++i) r.Step();
        Check(!r.wheel.open(), "but none that nobody sees");
        Check(std::string_view(r.wheel.TakeNote()).starts_with("shut, for no picture"), "and it says why");
    }
    Rig gone = opened();
    gone.raw.input.right.primary = true;
    gone.mute = true;
    for (int i = 0; i < 110; ++i) gone.Step();
    Check(!gone.wheel.open() && gone.cancelled && std::string_view(gone.wheel.TakeNote()).starts_with("shut, for the game named no items"),
          "a game that says nothing for longer ends it");

    Rig early = opened(false);
    early.raw.input.right.primary = true;
    for (int i = 0; i < 5; ++i)
        Check(!early.Step().input.right.primary && early.wheel.open() && !early.switches, "an A before the picture of the tab neither shuts the wheel nor reaches the game");
    early.wheel.Drew();
    Check(!early.Step().input.right.primary && early.switches == 1, "and turns it as the picture is there");
    early.wheel.Drew();
    Check(!early.Step().input.right.primary && early.switches == 1, "once");
    Rig brief = opened(false);
    brief.raw.input.right.primary = true;
    brief.Step();
    brief.raw.input.right.primary = false;
    brief.Step();
    brief.wheel.Drew();
    brief.Step();
    Check(!brief.switches && brief.wheel.open(), "one that was let go before does nothing");
    Rig away = opened(false);
    away.raw.input.right.primary = true;
    away.Step();
    Check(!away.Step(0, false, false, false).input.right.primary && !away.wheel.open(), "a wrist that goes away ends it");
    Check(!away.Step(0, false, false, false).input.right.primary, "and the held A is still none of the game's");
}

}  // namespace

int main() { SlowGame(); }
