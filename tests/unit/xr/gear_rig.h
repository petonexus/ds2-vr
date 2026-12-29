// The wheel with a game, a head and two hands that a test moves frame by frame.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "xr/gear_wheel.h"

inline void Check(bool condition, const char* reason) {
    if (condition) return;
    std::fprintf(stderr, "gear pages: %s\n", reason);
    std::exit(1);
}

struct Rig {
    xr::GearWheel wheel;
    xr::ControllerFrame raw;
    core::GearList page;
    unsigned pages = 0, chosen = 0, taken = 0, switches = 0, opened_on = 99;
    bool delayed = false, cancelled = false, busy = false, mute = false;  // busy: the game has not taken the choice yet, mute: nor named its items
    std::optional<xr::WheelPoint> ray;
    std::uint64_t now = 100;
    Rig() {
        raw.focused = raw.input.left.active = raw.input.right.active = true;
        raw.pose.left.grip.valid = raw.pose.left.grip.tracked = true;
        raw.pose.right.grip.valid = raw.pose.right.grip.tracked = true;
        page.count = 2;
        page.more = true;
        page.rows[0].slot = 3;
        page.rows[1].slot = 7;
    }

    xr::ControllerFrame Step(float push = 0, bool x = false, bool y = false, bool raised = true) {
        auto frame = raw;
        frame.input.right.stick_y = push;
        frame.input.left.primary = x;
        frame.input.left.secondary = y;
        wheel.Follow(raised, frame, now += 11, [&](core::GearAction action, unsigned slot, std::uint64_t) {
            if (action == core::GearAction::Choose) chosen = slot;
            if (action == core::GearAction::Take) taken = slot;
            if (action == core::GearAction::Cancel) cancelled = true;
            if (action == core::GearAction::Open) opened_on = slot;
            if (action == core::GearAction::SwitchTab) {
                ++switches;
                page = {};
                page.tab = core::GearTab::Tools;
                page.count = 1;
                page.rows[0] = {18, core::Gear::Ladder};
            }
            if (action == core::GearAction::NextPage) {
                ++pages;
                page.more = !page.more;
                page.page = page.more ? 0 : 1;
                page.rows[0].slot = page.more ? 3 : 43;
                page.rows[1].slot = page.more ? 7 : 95;
            }
            if (mute || (delayed && pages) || (busy && (chosen || taken))) return std::optional<core::GearList>{};
            return std::optional(page);
        }, ray);
        return frame;
    }
    void Open() {
        Step();
        Step(1);
        Check(wheel.open(), "up opens the wheel");
        Step();
        Step(1);
        Step();
        Check(wheel.selected() == 3, "first page shows a candidate");
    }
};
