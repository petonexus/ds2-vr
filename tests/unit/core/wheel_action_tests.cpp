// The Actions tab: only what works has a row, each row is its own action, and a press of the game's button ends by itself.
#include "core/gear_list.h"

#include <cstdio>
#include <cstdlib>
#include <set>

namespace {

using namespace core;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "wheel action: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    using enum GearTab;
    Check(NextTab(Weapons, false) == Tools && NextTab(Weapons, true) == Tools, "A goes from the weapons to the tools as ever");
    Check(NextTab(Tools, true) == Projects && NextTab(Projects, true) == Actions && NextTab(Projects, false) == Actions,
          "to the projects of a held PCC, and then to the actions");
    Check(NextTab(Signs, false) == Signs && NextTab(Signs, true) == Signs, "in the signs A stays there, for their own views");
    Check(NextTab(Tools, false) == Actions && NextTab(Actions, false) == Weapons && NextTab(Actions, true) == Weapons,
          "without one to the actions, and back to the weapons");

    for (unsigned i = 0; i < 256; ++i) {
        const auto action = ActionOf(i);
        Check(action == WheelAction::None ? i <= kCanteenSlot || i >= SlotOf(WheelAction::Count) : SlotOf(action) == i,
              "the slot of an action is no item's, and no other action's");
    }
    const auto all = ListActions(0, [](WheelAction) { return true; });
    Check(all.tab == Actions && all.count == 8 && !all.more, "eight actions fit one page");
    std::set<unsigned> slots;
    for (unsigned i = 0; i < all.count; ++i) {
        Check(all.rows[i].kind == Gear::Action && ActionOf(all.rows[i].slot) != WheelAction::None, "a row of the tab is an action");
        slots.insert(all.rows[i].slot);
    }
    Check(slots.size() == all.count, "and each is there once");
    Check(ListActions(1, [](WheelAction) { return true; }).count == 0, "a page that is not there is empty");
    Check(!ListActions(0, [](WheelAction) { return false; }).count, "an action that does not work has no row");

    const auto real = ListActions(0);
    Check(real.count, "something works");
    for (unsigned i = 0; i < real.count; ++i) {
        const auto action = ActionOf(real.rows[i].slot);
        Check(OwnAction(action) || PressOf(action).confirmed(), "no row without a way into the game that is confirmed");
        Check(!OwnAction(action) || !PressOf(action).buttons, "what the mod does itself presses nothing");
    }
    Check(real.rows[0].slot == SlotOf(WheelAction::LookFar), "looking far comes first");
    Check(PressOf(WheelAction::CallOut).buttons == kPadBack && PressOf(WheelAction::CallOut).ms == 120, "a call is the press that was seen to call");
    for (const auto open : {WheelAction::None, WheelAction::Mark, WheelAction::Rest, WheelAction::FloatingCarrier, WheelAction::Sign, WheelAction::Count})
        Check(!Works(open), "a button that may do something else is no action");

    ActionHold hold;
    Check(!hold.Buttons(100), "nothing is held unasked");
    hold.Begin({kPadBack, 200});
    unsigned held = 0;
    for (std::uint64_t now = 1000; now < 3000; now += 11) {
        const auto buttons = hold.Buttons(now);
        Check(!buttons || buttons == kPadBack, "no other button");
        if (buttons) held = static_cast<unsigned>(now - 1000);
    }
    Check(held >= 190 && held < 200, "for its own time, counted from the first frame that can press it");
    for (const ActionPress wrong : {ActionPress{kPadBack, 0}, {0, 200}, {kPadBack, 60000}}) {
        hold.Begin(wrong);
        Check(!wrong.confirmed() && !hold.Buttons(5000), "a press that cannot be right is none");
    }
    std::puts("wheel_action: ok");
}
