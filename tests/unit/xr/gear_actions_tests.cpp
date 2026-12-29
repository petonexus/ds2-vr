// The Actions tab in the wheel: one choice, told to the session once, and nothing asked of the game's own wheel.
#include "core/sign_page.h"
#include "xr/gear_wheel.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

void Check(bool condition, const char* reason) {
    if (condition) return;
    std::fprintf(stderr, "gear actions: %s\n", reason);
    std::exit(1);
}

struct Rig {
    xr::GearWheel wheel;
    xr::ControllerFrame raw;
    core::GearTab tab = core::GearTab::Weapons;
    std::vector<core::GearAction> asked;
    std::uint64_t now = 100;
    std::optional<xr::WheelPoint> ray;
    unsigned chosen = 0;
    bool refuses = false;  // the only sign

    Rig() {
        raw.focused = raw.input.left.active = raw.input.right.active = true;
        raw.pose.left.grip.valid = raw.pose.left.grip.tracked = raw.pose.right.grip.valid = raw.pose.right.grip.tracked = true;
    }
    core::GearList Page() const {
        if (tab == core::GearTab::Actions) return core::ListActions(0, [](core::WheelAction) { return true; });
        core::GearList page;
        page.tab = tab;
        page.count = 1;
        if (tab == core::GearTab::Signs) {
            page.rows[0] = {core::SlotOfSign(12), core::Gear::Sign};
            page.rows[0].empty = refuses;
            return page;
        }
        page.rows[0] = {5, core::Gear::Pistol};
        return page;
    }
    xr::ControllerFrame Step(float push = 0) {
        auto frame = raw;
        frame.input.right.stick_y = push;
        wheel.Follow(true, frame, now += 11, [&](core::GearAction action, unsigned slot, std::uint64_t) {
            if (action != core::GearAction::Poll) asked.push_back(action);
            if (action == core::GearAction::Open) tab = core::TabOfOpen(slot);
            if (action == core::GearAction::Choose) chosen = slot;
            if (action == core::GearAction::SwitchTab) tab = core::NextTab(tab, false);
            return std::optional(Page());
        }, ray);
        wheel.Drew();
        return frame;
    }
    void Steps(int count) { for (int i = 0; i < count; ++i) Step(); }
    void Press(bool& button) {
        button = true;
        Steps(3);
        button = false;
        Steps(3);
    }
    void ToActions() {
        Step();
        Step(1);
        Steps(3);
        Press(raw.input.right.primary);
        Check(tab == core::GearTab::Tools, "the first A is the tools");
        Press(raw.input.right.primary);
        Check(tab == core::GearTab::Actions && wheel.open(), "the second one the actions");
        asked.clear();
    }
};

}  // namespace

int main() {
    for (const bool hand : {true, false}) {
        Rig r;
        r.ToActions();
        if (hand) {
            r.ray = xr::WheelPoint{0, -.7f};
            r.Steps(5);
            r.raw.input.right.squeeze = 1;
            for (int i = 0; i < 5; ++i) Check(!r.Step().input.right.squeeze, "the closing hand holds no strap");
        } else {
            r.Step(1);
            r.Step(1);
            r.Steps(2);
            r.Press(r.raw.input.left.secondary);
        }
        Check(!r.wheel.open(), "the choice shuts the wheel");
        Check(r.wheel.TakeAction() == core::WheelAction::LookFar, "the first row is chosen");
        Check(r.wheel.TakeAction() == core::WheelAction::None && !r.wheel.TakeCanteen(), "once, and it is no canteen");
        for (const auto action : r.asked)
            Check(action == core::GearAction::Cancel, "the game's own wheel is asked for nothing");
        r.raw.input.right.squeeze = 0;
        r.ray.reset();
        r.Steps(5);
        Check(!r.wheel.owns_stick(), "and the controls are his again");
    }
    // The action Sign goes on to the signs in the same wheel, and only one of those is a choice.
    for (const bool hand : {true, false}) {
        Rig r;
        r.refuses = true;
        r.ToActions();
        constexpr float kSign = 7 * 2 * 3.14159265f / 8;  // the last of eight actions
        if (hand) {
            r.ray = xr::WheelPoint{.7f * std::sin(kSign), -.7f * std::cos(kSign)};
            r.Steps(5);
            Check(r.wheel.selected() == core::SlotOf(core::WheelAction::Sign), "the ray is on the last action");
            r.raw.input.right.squeeze = 1;
            r.Steps(5);
        } else {
            r.raw.input.right.stick_x = std::sin(kSign);
            r.Step(std::cos(kSign)), r.Step(std::cos(kSign));
            r.raw.input.right.stick_x = 0;
            r.Steps(2);
            r.Press(r.raw.input.left.secondary);
        }
        Check(r.wheel.open() && r.tab == core::GearTab::Signs, "the wheel stays open, on the signs");
        Check(r.wheel.TakeAction() == core::WheelAction::None && !r.chosen, "and nothing is chosen yet");
        r.ray = xr::WheelPoint{0, -.7f};
        r.Steps(20);
        if (hand) {
            Check(r.wheel.open() && !r.wheel.selected() && !r.chosen, "the hand that is still closed takes no sign");
            for (int i = 0; i < 5; ++i) r.Step(1);
            Check(r.wheel.open() && !r.wheel.selected() && !r.chosen, "nor does the stick light one for it");
            r.Steps(5);
        }
        r.raw.input.right.squeeze = 0;
        r.Steps(5);
        Check(r.wheel.selected() == core::SlotOfSign(12), "the open hand points at one, also after the stick");
        r.raw.input.right.squeeze = 1;
        r.Steps(5);
        Check(r.wheel.open() && !r.chosen, "one that the game refuses is never chosen");
        r.raw.input.right.squeeze = 0;
        r.refuses = false;
        r.ray.reset();
        r.Steps(3);
        r.ray = xr::WheelPoint{0, -.7f};
        r.Steps(3);
        r.raw.input.right.squeeze = 1;
        r.Steps(5);
        Check(!r.wheel.open() && r.chosen == core::SlotOfSign(12), "one that it allows is, by the closing hand");
    }
    Rig straight;
    straight.Step();
    straight.raw.input.right.stick_x = 1;
    straight.Steps(3);
    straight.raw.input.right.stick_x = 0;
    straight.Steps(2);
    Check(straight.wheel.open() && straight.tab == core::GearTab::Actions, "the stick to the right opens the actions at once");
    straight.Press(straight.raw.input.right.primary);
    Check(straight.wheel.open() && straight.tab == core::GearTab::Weapons, "and A goes on from there");
    Rig left;
    left.ToActions();
    left.Press(left.raw.input.right.primary);
    Check(left.tab == core::GearTab::Weapons && left.wheel.TakeAction() == core::WheelAction::None, "A goes on to the weapons");
    std::puts("gear_actions: ok");
}
