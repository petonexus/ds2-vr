// The tutorial observes normal controller input. It must never decide what to equip.
#include "gear_rig.h"
#include "core/wheel_tutorial.h"

namespace {
using enum core::WheelCue;

void OpenAndChoose() {
    Rig r;
    r.page.tab = core::GearTab::Weapons;
    r.Step();
    r.Step(1);
    Check(r.wheel.tutorial_cue() == Center, "the same push cannot open the wheel and choose an item");
    r.Step(1);
    Check(r.wheel.tutorial_cue() == Center, "show the release step until the stick actually rests");
    r.Step();
    Check(r.wheel.tutorial_cue() == Point, "after release the hand or stick may choose");
    r.Step(-1);
    r.wheel.Drew();
    Check(r.wheel.tutorial_cue() == Confirm, "a real selection prompts confirmation");
    r.Step(0, false, true);
    Check(!r.wheel.TakeEquipmentChoice(), "pressing Y alone has not completed the tap");
    r.Step();
    Check(!r.wheel.TakeEquipmentChoice(), "the native selection has not answered yet");
    r.page.accepted = true;
    r.Step();
    Check(r.chosen == 7 && r.wheel.TakeEquipmentChoice() && !r.wheel.TakeEquipmentChoice(), "count one completed tap once");

    Rig hand;
    hand.page.tab = core::GearTab::Tools;
    hand.Step();
    hand.Step(-1);
    hand.ray = xr::WheelPoint{0, -.8f};
    hand.Step();
    hand.wheel.Drew();
    hand.raw.input.right.squeeze = 1;
    hand.Step();
    hand.raw.input.right.squeeze = 0;
    hand.page.accepted = true;
    hand.Step();
    Check(hand.chosen == 3 && hand.wheel.TakeEquipmentChoice(), "point and grip counts too");
}

void FinishAndLower() {
    for (const bool committed : {false, true}) {
        Rig r;
        r.page.tab = core::GearTab::Weapons;
        r.Open();
        r.wheel.Drew();
        r.Step(0, false, true);
        r.Step();
        r.page.accepted = committed;
        r.Step(0, false, false, false);
        Check(r.cancelled && r.wheel.TakeEquipmentChoice() == committed, "lowering the wrist keeps only a choice already accepted");
    }
    Rig tool;
    tool.page.tab = core::GearTab::Tools;
    tool.page.rows[0] = {core::kCanteenSlot, core::Gear::Canteen};
    tool.Step();
    tool.Step(-1);
    tool.Step();
    tool.Step(1);
    tool.wheel.Drew();
    tool.Step(1, true);
    Check(tool.wheel.TakeCanteen() && tool.wheel.TakeEquipmentChoice(), "the canteen is handled locally even with X");
}

void RejectFalsePositives() {
    Rig refused;
    refused.page.tab = core::GearTab::Weapons;
    refused.Open();
    refused.wheel.Drew();
    refused.Step(0, false, true);
    refused.Step();
    refused.Step();
    Check(refused.chosen && !refused.wheel.TakeEquipmentChoice(), "a choice refused by the game is not a success");
    Rig cancel;
    cancel.page.tab = core::GearTab::Weapons;
    cancel.Open();
    cancel.wheel.Drew();
    cancel.Step(0, false, false, false);
    Check(!cancel.wheel.TakeEquipmentChoice(), "lowering the wrist never completes the lesson");
    for (auto tab : {core::GearTab::Tools, core::GearTab::Weapons, core::GearTab::Actions, core::GearTab::Projects}) {
        Rig r;
        r.page.tab = tab;
        r.page.rows[0].empty = tab == core::GearTab::Tools;
        r.page.rows[0].equipped = tab == core::GearTab::Weapons;
        r.Open();
        r.wheel.Drew();
        Check(r.wheel.tutorial_cue() != Confirm, "keep native labels for unavailable items and other tabs");
        r.Step(0, false, true);
        r.Step();
        Check(!r.wheel.TakeEquipmentChoice(), "an empty item, held item or other tab never counts");
    }
}
}  // namespace

int main() {
    FinishAndLower();
    OpenAndChoose();
    RejectFalsePositives();
}
