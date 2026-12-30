// The sticks of the controllers as a gamepad's: XInput's range, and nothing from a hand that is lost or a headset that is not
// in focus.
#include "xr/pad_sample.h"
#include "xr/gear_wheel.h"
#include "xr/menu_button.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <utility>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "pad sample: %s\n", what);
    std::exit(1);
}

void MenuBindings() {
    for (const int binding : {0, 1, 2}) {
        core::ControlMap map;
        std::swap(map.sources[0], map.sources[binding]);
        xr::ControllerFrame raw;
        raw.focused = raw.input.left.active = raw.input.right.active = true;
        raw.input.left.menu = raw.input.right.primary = true;
        raw.input.left.stick_x = .7f;
        raw.input.right.stick_y = -.5f;
        auto frame = raw;
        xr::BindControls(frame, map);
        const auto expected = binding == 0 ? core::kPadStart : binding == 1 ? core::kPadLeftStick : core::kPadRightStick;
        Check(xr::PadKeysFromFrame(frame).buttons == (expected | core::kPadA) &&
                  frame.input.left.stick_x == .7f && frame.input.right.stick_y == -.5f,
              "physical Menu takes the chosen click's place without changing axes or face buttons");
        if (binding == 0) continue;
        const auto hand = binding == 1 ? xr::Hand::Left : xr::Hand::Right;
        raw.input.left.menu = false;
        raw.input[hand].click_inactive = true;
        frame = raw;
        xr::BindControls(frame, map);
        Check(xr::MenuLost(frame) && !frame.input[hand].click_inactive, "loss of a mapped click is loss of Menu");
        raw.input[hand].click_inactive = false;
        raw.input.left.menu_inactive = true;
        xr::BindControls(raw, map);
        Check(!xr::MenuLost(raw) && raw.input[hand].click_inactive, "an unavailable original Menu disables only its new click");
    }
}

void AllBindings() {
    int tested = 0;
    for (int profile : {0, 1}) {
        for (int slot = 0; slot < 13; ++slot) {
            for (int source = 0; source <= 13; ++source) {
                if (slot == source) continue;
                core::ControlMap map{profile};
                if (source == 13) map.sources[slot] = source;
                else std::swap(map.sources[slot], map.sources[source]);
                if (!map.Valid()) continue;
                ++tested;
                // Use a single physical control at a time to catch dropped and duplicated keys.
                for (int press = 0; press <= 13; ++press) {
                    xr::ControllerFrame frame;
                    auto& l = frame.input.left;
                    auto& r = frame.input.right;
                    frame.focused = l.active = r.active = true;
                    l.trackpad_inactive = r.trackpad_inactive = profile == 0;
                    l.menu = press == 0 && !profile;
                    l.trackpad_click = press == 0 && profile;
                    l.stick_click = press == 1;
                    r.stick_click = press == 2;
                    r.primary = press == 3;
                    r.secondary = press == 4;
                    l.primary = press == 5;
                    l.secondary = press == 6;
                    l.trigger = press == 7 ? .7f : 0;
                    r.trigger = press == 8 ? .7f : 0;
                    l.squeeze = press == 9 ? .7f : 0;
                    r.squeeze = press == 10 ? .7f : 0;
                    l.stick_x = l.stick_y = press == 11 ? -.6f : 0;
                    r.stick_x = r.stick_y = press == 12 ? -.6f : 0;
                    r.trackpad_click = press == 13 && profile;
                    xr::BindControls(frame, map);
                    const bool output[] = {l.menu, l.stick_click, r.stick_click, r.primary, r.secondary, l.primary, l.secondary,
                                           l.trigger == .7f, r.trigger == .7f, l.squeeze == .7f, r.squeeze == .7f,
                                           l.stick_x == -.6f && l.stick_y == -.6f, r.stick_x == -.6f && r.stick_y == -.6f};
                    for (int i = 0; i < 13; ++i)
                        Check(output[i] == (map.sources[i] == press), "each physical press reaches only its assignment");
                }
            }
        }
    }
    Check(tested == 119, "all choices in both profiles were tested");
}

void CrossHandBindings() {
    core::ControlMap map;
    map.sources = {4, 3, 2, 0, 1, 5, 6, 10, 7, 9, 8, 12, 11};
    xr::ControllerFrame raw;
    raw.focused = raw.input.right.active = true;
    raw.input.right.primary = raw.input.right.secondary = raw.input.right.thumb_touch = true;
    raw.input.right.stick_y = -.5f;
    raw.input.right.squeeze = .8f;
    raw.input.right.trigger = .7f;
    raw.pose.right.grip.tracked = raw.pose.right.grip.valid = true;
    raw.input.left.primary = raw.input.left.menu = true;  // stale values with the left controller off
    auto frame = raw;
    xr::BindControls(frame, map);
    Check(!xr::MenuLost(frame) && frame.input.left.menu && frame.input.left.stick_click && frame.input.right.primary_inactive &&
              !frame.input.left.active && !frame.input.left.thumb_touch && frame.input.right.thumb_touch,
          "a cycle of buttons reads the original hands, without moving a thumb or waking up a controller");
    Check(!frame.input.left.ThumbDown() && frame.input.right.ThumbDown(), "the mapped click did not curl the other thumb");
    Check(xr::PadKeysFromFrame(frame) == core::PadKeys{core::kPadStart | core::kPadLeftStick | core::kPadRightShoulder, 204, 0},
          "a missing controller only takes its physical buttons with it");
    Check(xr::PadSticksFromFrame(frame) == core::PadSticks{{0, -16384}, {}} && !frame.pose.left.grip.valid &&
              frame.pose.right.grip.tracked, "a moved stick follows tracking of its source without moving the hands");
    frame.pose.right.grip.tracked = false;
    Check(xr::PadSticksFromFrame(frame) == core::PadSticks{}, "losing the physical stick stops walking");
    raw.input.right.secondary_inactive = raw.input.right.squeeze_inactive = true;
    raw.input.right.lost_squeeze = raw.input.right.lost_pressure = .8f;
    frame = raw;
    xr::BindControls(frame, map);
    Check(xr::MenuLost(frame) && !frame.input.left.menu && frame.input.left.trigger_inactive && !frame.input.left.trigger &&
              frame.input.left.lost_pressure == .8f && frame.input.right.lost_pressure == 0,
          "losing B and the right grip interrupts only the assigned Menu and left trigger");
    raw.focused = false;
    xr::BindControls(raw, map);
    Check(xr::MenuLost(raw) && xr::PadKeysFromFrame(raw) == core::PadKeys{}, "an unfocused map cannot issue a key");
}

void InputAvailability() {
    xr::ControllerFrame frame;
    auto& l = frame.input.left;
    auto& r = frame.input.right;
    l.active = r.active = true;
    Check(xr::ControlInputs(frame, false) == -1, "ignore a sample without focus");
    frame.focused = true;
    Check(xr::ControlInputs(frame, false) == 8191 && xr::ControlInputs(frame, true) == (8191 | 16384),
          "Touch and Index with Touch emulation both have the original 13 sources");
    l.menu_inactive = true;
    l.trackpad_inactive = r.trackpad_inactive = false;
    Check(xr::ControlInputs(frame, false) == 8190 && xr::ControlInputs(frame, true) == 65535,
          "Index strips replace the missing Menu and add the right pad only when selected");
    l.trackpad_click = r.stick_click = r.primary = true;
    l.trigger = r.squeeze = 1;
    Check(xr::ControlInputs(frame, true) == 65535, "a capability report contains no presses or pressure values");
    l.click_inactive = r.primary_inactive = l.secondary_inactive = l.trigger_inactive = r.squeeze_inactive = r.stick_inactive = true;
    const int missing = (1 << 1) | (1 << 3) | (1 << 6) | (1 << 7) | (1 << 10) | (1 << 12);
    Check(xr::ControlInputs(frame, true) == (65535 ^ missing), "inactive sources are identified by side and type");
    r.active = false;
    Check(xr::ControlInputs(frame, true) == -1, "ignore a sample with one controller off");
}

void MissingIndex() {
    xr::ControllerFrame frame;
    frame.focused = frame.input.left.active = frame.input.right.active = true;
    frame.input.left.menu = true;
    core::ControlMap map{1};
    xr::BindControls(frame, map);
    Check(frame.input.left.menu && !xr::MenuLost(frame), "Touch emulation still has its original Menu");
    map.sources[0] = 13;
    frame.input.right.trackpad_click = true;  // stale
    xr::BindControls(frame, map);
    Check(!frame.input.left.menu && xr::MenuLost(frame), "missing explicit trackpad input is not a release");
}

void Gear() {
    using core::GearAction;
    struct Rig {
        xr::GearWheel wheel;
        xr::ControllerFrame hands;
        std::uint64_t now = 100;
        unsigned opens = 0, picks = 0;
        Rig() {
            hands.focused = hands.input.left.active = hands.input.right.active = true;
            hands.pose.left.grip.valid = hands.pose.left.grip.tracked = true;
            hands.pose.right.grip.valid = hands.pose.right.grip.tracked = true;
        }
        xr::ControllerFrame Step(float x, float y, bool tap, bool watch = true) {
            auto frame = hands;
            frame.input.right.stick_x = x;
            frame.input.right.stick_y = y;
            frame.input.left.secondary = tap;
            wheel.Follow(watch, frame, now += 11, [&](GearAction action, unsigned slot, std::uint64_t) {
                if (action == GearAction::Open) ++opens;
                if (action == GearAction::Choose) {
                    Check(slot == 12, "tap selects the displayed slot");
                    ++picks;
                }
                core::GearList rows;
                rows.count = 4;
                for (unsigned i = 0; i < rows.count; ++i) rows.rows[i].slot = static_cast<std::uint8_t>(11 + i);
                return std::optional(rows);
            });
            return frame;
        }
        void Open() {
            Step(0, 0, false);
            const auto intercepted = Step(0, 1, false);
            Check(wheel.open() && opens == 1 && !intercepted.input.right.stick_y, "up at the watch opens the wheel once");
            Step(0, 0, false);
            const auto highlighted = Step(1, 0, false);
            Check(!highlighted.input.right.stick_x && wheel.selected() == 12, "moving right selects without turning");
            Step(0, 0, false);
        }
    };
    Rig game;
    Check(game.Step(1, 0, false, false).input.right.stick_x == 1 &&
          game.Step(0, 0, true, false).input.left.secondary && !game.opens, "normal turns and Y are untouched");
    game.Step(0, 1, false, false);
    game.Step(0, 1, false);
    Check(!game.opens, "a held stick cannot open a wheel");
    Rig missing;
    missing.Open();
    missing.hands.input.right.stick_inactive = true;
    missing.Step(0, 0, false);
    Check(!missing.wheel.open(), "an unbound stick cancels the wheel without a selection");
    game.Open();
    game.wheel.Drew();
    Check(!game.Step(0, 0, true).input.left.secondary && !game.picks, "a press cannot leak to the normal draw or backpack");
    game.Step(0, 0, false);
    game.Step(0, 0, false);
    Check(game.picks == 1 && !game.wheel.open(), "a short Y release confirms one visible item");
    for (int cancel = 0; cancel < 12; ++cancel) {
        Rig rig;
        rig.Open();
        if (cancel != 0) rig.wheel.Drew();
        rig.Step(0, 0, true);
        if (cancel == 1) rig.hands.focused = false;
        if (cancel == 2) rig.hands.pose.right.grip.tracked = false;
        if (cancel == 3) rig.hands.input.left.secondary_inactive = true;
        if (cancel == 4) rig.hands.input.right.trigger = .7f;
        if (cancel == 5) rig.now += 500;
        if (cancel == 6) rig.hands.input.left.menu = true;
        if (cancel == 7) for (int i = 0; i < 45; ++i) rig.Step(0, 0, true);
        if (cancel == 9) rig.hands.input.left.trigger_inactive = true;
        if (cancel == 10) rig.hands.input.right.trigger_inactive = true;
        if (cancel == 11) for (int i = 0; i < 10; ++i) rig.Step(0, 0, true);  // no rendered overlay for over 100 ms
        const auto release = rig.Step(0, 0, false, cancel != 8);
        Check(!release.input.right.trigger, "a conflicting trigger cannot fire when the wheel closes");
        Check(!rig.picks, "no choice without a displayed row, focus, tracking, quiet controls, a fresh tap and a watch");
    }
    for (const bool first_frame : {false, true}) {
        Rig invisible;
        invisible.Open();
        if (first_frame) invisible.wheel.Drew();
        for (int i = 0; i < 36; ++i) invisible.Step(0, 0, false);
        Check(invisible.wheel.open(), "a short delay while drawing the wheel can recover");
        for (int i = 0; i < 10; ++i) invisible.Step(0, 0, false);
        Check(!invisible.wheel.open() && !invisible.picks, "half a second without an overlay dismisses an invisible wheel");
        Check(invisible.Step(1, 0, false, false).input.right.stick_x == 1, "the timeout gives back the centred stick");
    }
    Rig visible;
    visible.Open();
    for (int i = 0; i < 320; ++i) {
        visible.wheel.Drew();
        visible.Step(0, 0, i >= 300);
    }
    visible.wheel.Drew();
    visible.Step(0, 0, false);
    Check(visible.picks == 1 && !visible.wheel.open(), "a visible wheel allows a deliberate choice after several seconds");
    Rig held;
    held.hands.input.right.trigger = .15f;
    held.Step(0, 0, false);
    held.Step(0, 1, false);
    Check(!held.opens, "a partial trigger pull must not open the wheel");
    for (const bool right : {false, true}) {
        Rig partial;
        partial.Open();
        partial.wheel.Drew();
        partial.Step(0, 0, true);
        auto& hand = right ? partial.hands.input.right : partial.hands.input.left;
        hand.trigger = .15f;
        const auto cancel = partial.Step(0, 0, false);
        Check(!partial.picks && !partial.wheel.open() && !cancel.input.left.trigger && !cancel.input.right.trigger,
              "38/255 is enough to fire and must cancel the wheel without leaking either trigger");
        hand.trigger = .7f;
        partial.Step(0, 0, false, false);
        hand.trigger = .15f;
        const auto still = partial.Step(0, 0, false, false);
        Check(!still.input.left.trigger && !still.input.right.trigger, "a partial release cannot clear the trigger block");
        partial.hands.input.left.stick_y = .8f;
        hand.trigger = 16.0f / 255;
        partial.Step(0, 0, false, false);
        hand.trigger = .9f;
        const auto fresh = partial.Step(0, 0, false, false);
        Check((right ? fresh.input.right.trigger : fresh.input.left.trigger) == .9f,
              "a fresh pull after a true release is available even while moving");
    }
    Rig low;
    low.hands.input.right.trigger = 16.0f / 255;
    low.hands.input.left.trigger = .05f;
    low.hands.input.left.squeeze = low.hands.input.right.squeeze = .12f;
    low.Open();
    low.wheel.Drew();
    const auto touch = low.Step(0, 0, true);
    const auto accept = low.Step(0, 0, false);
    const auto pending = low.Step(0, 0, false);
    for (const auto& f : {touch, accept, pending}) {
        Check(!f.input.right.trigger && !f.input.left.trigger && !f.input.right.squeeze && !f.input.left.squeeze,
              "even small pressures stay zero while selecting and waiting for the game");
    }
    Check(low.picks == 1, "released triggers allow a deliberate choice");
    Rig lost;
    lost.Open();
    lost.hands.input.right.trigger_inactive = true;
    lost.Step(0, 0, false);
    lost.hands.input.right.trigger_inactive = false;
    lost.hands.input.right.trigger = .15f;
    Check(!lost.Step(0, 0, false, false).input.right.trigger, "binding loss cannot release a trigger for the next frame");
    Rig waiting;
    waiting.Open();
    waiting.wheel.Drew();
    waiting.Step(0, 0, true);
    waiting.Step(0, 0, false);
    waiting.hands.input.right.trigger = .15f;
    Check(!waiting.Step(0, 0, false).input.right.trigger && !waiting.Step(0, 0, false, false).input.right.trigger,
          "a pull while waiting for the game is withheld until release");
    Rig off;
    off.Open();
    off.Step(1, 0, false);
    Check(!off.Step(1, 0, false, false).input.right.stick_x && !off.Step(1, 0, false, false).input.right.stick_x,
          "a turn cannot leak when the wrist goes down");
    off.Step(0, 0, false, false);
    Check(off.Step(1, 0, false, false).input.right.stick_x == 1, "a fresh push turns again");

    Rig hidden;
    hidden.Open();
    hidden.wheel.Drew();
    hidden.Step(1, 0, true);
    hidden.hands.pose.right.grip.tracked = false;
    hidden.Step(1, 0, true);
    hidden.Step(0, 0, false);  // an untracked frame may momentarily report centred axes and released buttons
    hidden.hands.pose.right.grip.tracked = true;
    const auto regained = hidden.Step(1, 0, true, false);
    Check(!hidden.wheel.open() && !hidden.picks && !regained.input.right.stick_x && !regained.input.left.secondary,
          "an untracked release cannot give the equipment button or stick back to the world");
    hidden.Step(0, 0, false, false);
    Check(hidden.Step(1, 0, true, false).input.right.stick_x == 1, "tracked neutral releases the stick for the next push");
}

}  // namespace

int main() {
    MenuBindings();
    AllBindings();
    CrossHandBindings();
    InputAvailability();
    MissingIndex();
    Gear();
    using core::PadSticks;
    xr::ControllerFrame frame;
    frame.focused = true;
    frame.input.left.active = frame.input.right.active = true;
    frame.pose.left.grip.valid = frame.pose.left.grip.tracked = true;
    frame.pose.right.grip.valid = frame.pose.right.grip.tracked = true;
    frame.input.left.stick_x = 0.5f;
    frame.input.left.stick_y = -1.0f;
    frame.input.right.stick_x = 1.0f;
    frame.input.right.stick_y = 0.25f;
    const PadSticks both{{16384, -32768}, {32767, 8192}};
    Check(xr::PadSticksFromFrame(frame) == both, "both sticks keep their side and axis, from -32768 to 32767");
    Check(xr::PadKeysFromFrame(frame) == core::PadKeys{}, "sticks alone invent no buttons or triggers");

    frame.input.left.stick_x = 1.5f;
    frame.input.right.stick_y = -2.0f;
    const auto bounded = xr::PadSticksFromFrame(frame);
    Check(bounded.left.x == 32767 && bounded.right.y == -32768, "a stick past its range stops at the ends of it");
    frame.input.left.stick_x = std::numeric_limits<float>::quiet_NaN();
    Check(xr::PadSticksFromFrame(frame).left == core::PadStick{} && xr::PadSticksFromFrame(frame).right.x == 32767,
          "a number that is not one neutralizes only its own stick");
    frame.input.left.stick_x = 0.5f;
    frame.input.right.stick_y = 0.25f;

    frame.input.right.squeeze = 1;
    auto world = xr::PadFromFrame(7, frame);
    Check(world.keys.buttons == core::kPadRightShoulder, "in a menu a squeezed grip is the shoulder button of its side");
    xr::ForTheWorld(world);
    Check(world.keys == core::PadKeys{} && world.sticks == PadSticks{both.left, {}} && world.time == 7,
          "in the world one grip presses nothing, and the right stick stays with the mod");
    frame.input.left.squeeze = 1;
    frame.input.left.primary = true;
    world = xr::PadFromFrame(8, frame);
    xr::ForTheWorld(world);
    Check(world.keys == core::PadKeys{core::kPadX, 255, 255}, "both grips hold the straps, and other buttons go on");
    world = xr::PadFromFrame(8, frame);
    xr::ForTheWorld(world, true, false);
    Check(world.keys == core::PadKeys{core::kPadX, 0, 0}, "with a gun out the grips hold no straps, which would fire, and a grip away from the gun does nothing");
    world = xr::PadFromFrame(8, frame);
    xr::ForTheWorld(world, true, true);
    Check(world.keys == core::PadKeys{core::kPadX, 255, 0}, "and a left hand that holds the gun brings up its aim");
    frame.input.left.squeeze = frame.input.right.squeeze = 0;
    frame.input.left.primary = false;
    for (const float x : {0.0f, 1.0f}) {
        frame.input.right.stick_x = x;
        frame.input.right.stick_y = -0.8f;
        world = xr::PadFromFrame(9, frame);
        xr::ForTheWorld(world);
        Check(world.keys.buttons == (x == 0 ? core::kPadRightShoulder : 0), "the right stick crouches when it is pushed down, not aside");
    }
    frame.input.right.stick_x = 1;
    frame.input.right.stick_y = 0.25f;

    // A thumb seldom reaches the rim, and the game walks slower short of it: 3.4 m/s at the rim, 2.9 at 80 %, 1.5 at half
    // (run S013, 015). In the world 85 % of the travel is all of it.
    const auto walked = [&](float x, float y) {
        frame.input.left.stick_x = x;
        frame.input.left.stick_y = y;
        auto pad = xr::PadFromFrame(10, frame);
        xr::ForTheWorld(pad);
        return pad.sticks.left;
    };
    Check(walked(0, 0.85f) == core::PadStick{0, 32767} && walked(0, -0.9f) == core::PadStick{0, -32768},
          "in the world 85 % of the stick's travel walks as fast as all of it");
    Check(walked(0, 0.425f) == core::PadStick{0, 16384}, "and less of it walks as much more slowly");
    const auto aslant = walked(0.62f, 0.62f);
    Check(aslant.x == aslant.y && std::abs(aslant.x - 23170) < 40, "a push aslant keeps its way");
    Check(walked(0, 0) == core::PadStick{} && walked(0.5f, -1.0f) == both.left, "a stick at rest rests, and one past the rim is left as it is");
    frame.input.left.stick_y = 0.85f;
    Check(xr::PadSticksFromFrame(frame).left.y == 27852, "in a menu the stick is as it is");
    frame.input.left.stick_x = 0.5f;
    frame.input.left.stick_y = -1.0f;

    frame.pose.left.grip.tracked = false;
    Check(xr::PadSticksFromFrame(frame) == PadSticks{{}, both.right}, "tracking loss zeros only the affected hand");
    frame.focused = false;
    Check(xr::PadSticksFromFrame(frame) == PadSticks{}, "loss of focus leaves a neutral pad");
    frame.focused = true;
    Check(xr::PadSticksFromFrame(frame) == PadSticks{{}, both.right}, "the focused hand comes back");
}
