// Apply once to a fresh OpenXR sample, before the panel, scene controls and gamepad read it.
#pragma once

#include <algorithm>

#include "core/control_map.h"
#include "xr/touch_input.h"

namespace xr {

inline bool IndexMenu(const HandInput& left, bool index) { return index && !left.trackpad_inactive; }

// Record available physical sources before any remap. A missing hand or lost focus cannot replace a good reading.
// The high bits distinguish the selected preset from a runtime actually supplying its left pressure strip.
inline int ControlInputs(const ControllerFrame& frame, bool index) {
    const auto& l = frame.input.left;
    const auto& r = frame.input.right;
    if (!frame.focused || !l.active || !r.active) return -1;
    const bool strip = IndexMenu(l, index);
    const bool available[] = {strip || !l.menu_inactive, !l.click_inactive, !r.click_inactive,
                              !r.primary_inactive, !r.secondary_inactive, !l.primary_inactive, !l.secondary_inactive,
                              !l.trigger_inactive, !r.trigger_inactive, !l.squeeze_inactive, !r.squeeze_inactive,
                              !l.stick_inactive, !r.stick_inactive, index && !r.trackpad_inactive, index, strip};
    int bits = 0;
    for (int i = 0; i < 16; ++i)
        if (available[i]) bits |= 1 << i;
    return bits;
}

inline void BindControls(ControllerFrame& frame, const core::ControlMap& map) {
    if (!frame.focused || map == core::ControlMap{} || !map.Valid()) return;
    const auto& from = map.sources;
    // Snapshot both hands first. A cyclic assignment must read each physical value only once.
    const auto raw = frame.input;
    const auto& l = raw.left;
    const auto& r = raw.right;
    auto& left = frame.input.left;
    auto& right = frame.input.right;
    left.thumb_pressed = l.active && l.ThumbDown();
    right.thumb_pressed = r.active && r.ThumbDown();
    left.thumb_sampled = right.thumb_sampled = true;

    // SteamVR may still supply Touch instead of Index. Trust the actions available on this hand.
    struct Button { bool down, missing; };
    const auto menu = IndexMenu(l, map.profile == 1) ? Button{l.trackpad_click, !l.active}
                                                    : Button{l.menu, !l.active || l.menu_inactive};
    const Button buttons[] = {
        menu, {l.stick_click, !l.active || l.click_inactive}, {r.stick_click, !r.active || r.click_inactive},
        {r.primary, !r.active || r.primary_inactive}, {r.secondary, !r.active || r.secondary_inactive},
        {l.primary, !l.active || l.primary_inactive}, {l.secondary, !l.active || l.secondary_inactive},
    };
    const auto button = [&](int slot, bool& value, bool& inactive) {
        const int source = from[slot];
        const Button key = source == 13 ? Button{r.trackpad_click, !r.active || r.trackpad_inactive} : buttons[source];
        inactive = key.missing;
        value = !inactive && key.down;
    };
    button(0, left.menu, left.menu_inactive);
    button(1, left.stick_click, left.click_inactive);
    button(2, right.stick_click, right.click_inactive);
    button(3, right.primary, right.primary_inactive);
    button(4, right.secondary, right.secondary_inactive);
    button(5, left.primary, left.primary_inactive);
    button(6, left.secondary, left.secondary_inactive);

    struct Pressure { float value, lost; bool missing; };
    const Pressure pressures[] = {
        {l.trigger, l.lost_trigger, !l.active || l.trigger_inactive}, {r.trigger, r.lost_trigger, !r.active || r.trigger_inactive},
        {l.squeeze, l.lost_squeeze, !l.active || l.squeeze_inactive}, {r.squeeze, r.lost_squeeze, !r.active || r.squeeze_inactive},
    };
    const auto hand = [&](HandInput& dest, int side) {
        const auto trigger = pressures[from[7 + side] - 7];
        const auto grip = pressures[from[9 + side] - 7];
        dest.trigger_inactive = trigger.missing;
        dest.squeeze_inactive = grip.missing;
        dest.trigger = trigger.missing ? 0 : trigger.value;
        dest.squeeze = grip.missing ? 0 : grip.value;
        dest.lost_trigger = trigger.lost;
        dest.lost_squeeze = grip.lost;
        dest.lost_pressure = (std::max)(trigger.lost, grip.lost);
        const auto& stick = from[11 + side] == 11 ? l : r;
        dest.stick_inactive = !stick.active || stick.stick_inactive;
        dest.stick_x = dest.stick_inactive ? 0 : stick.stick_x;
        dest.stick_y = dest.stick_inactive ? 0 : stick.stick_y;
        // Keep physical activity for haptics, poses and gestures. Pad controls follow the source.
        dest.mapped = !dest.active && (!dest.stick_inactive || !dest.click_inactive || !dest.primary_inactive ||
                                      !dest.secondary_inactive || !trigger.missing || !grip.missing);
    };
    hand(left, 0);
    hand(right, 1);
    frame.sticks_swapped = from[11] == 12;
}

}  // namespace xr
