// Which picture stands for each button that the game asks for, in the world and in a menu. With any argument it reads lines of
// "button hold function world" and answers each with the number of its picture, or -1, for the table of all actions.
#include "ds2/prompt_choice.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

#include "core/ideas.h"
#include "core/world_buttons.h"

namespace {

using core::ControlArt;

enum : int { kL1 = 109, kL2, kL3, kR1, kR2, kR3, kY, kX, kA, kB, kLeft, kRight, kUp, kDown, kStart, kView, kViewRight = 126 };

void Same(int button, bool hold, int function, bool world, ControlArt wanted, const char* why, ds2::PictureStyle style = {}) {
    const auto art = ds2::PictureOf({button, hold, function}, world, style);
    if (art == wanted) return;
    std::fprintf(stderr, "prompt choice: %s (button %d, function %d, got %d)\n", why, button, function, art ? static_cast<int>(*art) : -1);
    std::exit(1);
}
void World(int button, int function, ControlArt wanted, const char* why) { Same(button, false, function, true, wanted, why); }
void Held(int button, int function, ControlArt wanted, const char* why) { Same(button, true, function, true, wanted, why); }
void InMenu(int button, int function, ControlArt wanted, const char* why) { Same(button, false, function, false, wanted, why); }

void SwappedMenu() {
    using enum ControlArt;
    for (const auto button : {core::MenuButton::LeftStick, core::MenuButton::RightStick}) {
        const bool left = button == core::MenuButton::LeftStick;
        ds2::PictureStyle style;
        std::swap(style.controls.sources[0], style.controls.sources[left ? 1 : 2]);
        Same(kStart, false, 82, false, left ? LeftClick : RightClick, "the selected click closes a menu", style);
        Same(left ? kL3 : kR3, false, 86, false, Menu, "the original Menu button gives the selected click in menus", style);
        Same(kL3, false, 228, true, left ? Menu : LeftClick, "sprint follows the left click", style);
        Same(kA, false, 227, true, left ? RightClick : Menu, "jump follows the right click", style);
        Same(kStart, true, 158, true, left ? MenuRightClick : MenuLeftClick, "dismantling takes Menu and the other click", style);
        Same(kStart, false, 158, true, WatchFinger, "the watch still opens the game menu", style);
        Same(kR3, false, 214, true, Wheel, "a gesture takes precedence over the game's original click", style);
    }
}

void CustomLayout() {
    using enum ControlArt;
    // Cycle Menu, A, X and L3. Exchange grips with triggers, and sticks independently of their clicks.
    ds2::PictureStyle style{.controls = {0, {3, 0, 2, 5, 6, 1, 4, 10, 9, 7, 8, 12, 11}}};
    Same(kStart, false, 82, false, A, "a button can now open the panel", style);
    Same(kY, false, 178, true, X, "the cargo gesture loses its original A label when X takes over", style);
    Same(kX, true, 168, true, LeftClick, "interact follows the physical stick click", style);
    Same(kB, false, 188, true, Y, "the reload cue cannot still carry a B", style);
    Same(kDown, false, 59, false, RightDown, "list navigation uses the movement stick", style);
    Same(kR1, false, 226, true, LeftDown, "crouch follows the turning stick", style);
    Same(kR1, false, 177, true, LeftGrip, "fire follows the right trigger mapping", style);
    Same(kL2, false, 182, true, LeftTrigger, "the mapped left grip holds a strap", style);
    Same(kStart, true, 158, true, MenuRightClick, "both physical buttons survive a multi-way permutation", style);
    Same(kL1, false, 165, true, Scan, "a physical gesture remains on the same hand", style);
    style.controls = {1};
    Same(kStart, false, 82, false, LeftPad, "default Index Menu uses the left pressure pad", style);
    Same(kX, false, 74, false, IndexLeftA, "Index identifies the left A", style);
    Same(kA, false, 72, false, IndexRightA, "Index distinguishes the right A", style);
    style.controls.sources[1] = 13;
    Same(kL3, false, 228, true, RightPad, "an optional Index pressure pad can replace a click", style);
    Same(kStart, true, 158, true, TwoButtons, "a custom pair must not show both stick clicks", style);
    style.by_place = true;
    Same(kX, false, 74, false, LowerLeft, "position mode still distinguishes the left A", style);
}

// What the controllers send in the world for a part of them: the picture has to name the part that gives the asked button.
bool Gives(std::uint16_t part, std::uint16_t asked, std::uint64_t held_ms) {
    core::WorldButtons buttons;
    buttons.Enter(true, {});
    core::PadKeys keys{};
    for (std::uint64_t at = 1000; at < 1000 + held_ms; at += 10) {
        keys = {};
        keys.buttons = part;
        buttons.Apply(at, true, false, keys);
        if (held_ms <= 200 ? keys.buttons & asked : at > 1600 && !(keys.buttons & asked)) return held_ms <= 200;
    }
    if (held_ms > 200) return true;
    keys = {};
    buttons.Apply(1000 + held_ms, true, false, keys);
    return keys.buttons & asked;
}

}  // namespace

int main(int count, char**) {
    if (count > 1) {
        for (int button, hold, function, world; std::cin >> button >> hold >> function >> world;) {
            const auto art = ds2::PictureOf({button, hold != 0, function}, world != 0, {});
            std::printf("%d\n", art ? static_cast<int>(*art) : -1);
        }
        return 0;
    }
    using enum ControlArt;
    World(kY, 178, AHand, "cargo is picked up by the right A, or by the hand");
    World(kY, 181, AHand, "and handed over so");
    World(kY, 179, A, "a crystal only by the button");
    Held(kY, 178, Y, "a held Y is the left one, whatever it is for");
    World(kX, 192, XHand, "a use is the left X, or the hand that reaches out");
    Held(kX, 168, XHand, "a ride too");
    World(kX, 198, X, "a rest is the button alone");
    World(kA, 227, RightClick, "a jump is the click of the right stick");
    World(kB, 189, BFist, "a blow is B, or the fist");
    World(kB, 188, BMagazine, "a reload is B, or the magazine by hand");
    World(kB, 190, B, "the board is B");
    World(kR1, 195, Breath, "the breath is the hand at the mouth");
    World(kR1, 226, RightDown, "the crouch is the right stick, pushed down");
    World(kR1, 177, RightTrigger, "a shot is the right trigger, whichever button the game has");
    World(kR1, 239, None, "nothing lifts the front wheel");
    World(kL1, 165, Scan, "the scanner is the hand at the right ear");
    World(kL3, 228, LeftClick, "a sprint is the click of the left stick");
    World(kR3, 214, Wheel, "a far look is in the wheel");
    World(kR3, 0, None, "the click of the right stick is the jump, so nothing gives the game's own");
    World(kViewRight, 166, Wheel, "the call is in the wheel");
    World(kViewRight, 167, ThumbUp, "a like is the hand with its thumb up, and no part of the controllers");
    World(kView, 83, None, "no control is the View button");
    World(kRight, 252, Y, "the weapon is drawn by a tap of the left Y");
    Held(kRight, 252, EarRight, "its list is the stick of the hand at the ear");
    World(kLeft, 200, EarLeft, "and so is every other arrow");
    World(kUp, 255, EarUp, "up");
    World(kDown, 253, EarDown, "down");
    World(kStart, 158, WatchFinger, "the menu is the finger on the watch");
    Held(kStart, 158, BothClicks, "a held Start is both sticks clicked");
    for (const int side : {182, 184, 186}) World(kL2, side, LeftGrip, "a strap is held by the grip of its hand");
    for (const int side : {183, 185, 187}) Held(kR2, side, RightGrip, "of the right one too");
    World(kL2, 176, LeftTrigger, "a gun is aimed by the trigger");
    World(kR2, 234, RightTrigger, "and a vehicle driven by it");

    // The picture against what the controllers do. `core::PadKeys` has the parts under their Xbox names.
    if (!Gives(core::kPadA, core::kPadY, 100) || !Gives(core::kPadY, core::kPadY, 900) || !Gives(core::kPadX, core::kPadX, 900) ||
        !Gives(core::kPadB, core::kPadB, 100) || !Gives(core::kPadRightStick, core::kPadA, 100) || !Gives(core::kPadY, core::kPadRight, 100)) {
        std::fputs("prompt choice: a picture names a part that does not give the button\n", stderr);
        return 1;
    }

    InMenu(kA, 72, A, "a menu has the pad's own letters");
    InMenu(kY, 80, Y, "Y is Y there");
    InMenu(kL1, 78, LeftGrip, "its pages are the grips");
    InMenu(kR1, 79, RightGrip, "the right one too");
    InMenu(kL2, 76, LeftTrigger, "its tabs the triggers");
    InMenu(kDown, 59, LeftDown, "a list goes by the left stick");
    InMenu(kRight, 291, EarRight, "another arrow is the stick at the ear");
    InMenu(kStart, 82, Menu, "Start is the menu button");
    SwappedMenu();
    CustomLayout();
    InMenu(kR3, 86, RightClick, "a click is a click");
    InMenu(kViewRight, 88, WatchFinger, "View is the finger on the watch");
    Same(kView, true, 88, false, None, "which only taps");
    std::atomic<double> touch = 0;
    core::Ideas::Hear([&](std::string_view name, double) { return name == "idea.touch" ? &touch : nullptr; });
    InMenu(kViewRight, 88, None, "and with that turned off nothing is View");
    core::Ideas::Hear([](const char*, double) { return static_cast<const std::atomic<double>*>(nullptr); });

    for (const bool world : {false, true}) if (ds2::PictureOf({140, false, 178}, world, {}) || ds2::PictureOf({11, false, 11}, world, {})) {
        std::fputs("prompt choice: a button that is not known keeps the game's picture\n", stderr);
        return 1;
    }

    const ds2::PictureStyle plain{.hands = false}, places{.by_place = true};
    Same(kX, false, 192, true, X, "without the hands it is the button alone", plain);
    Same(kB, false, 188, true, B, "for the magazine too", plain);
    Same(kR1, false, 195, true, Breath, "but a gesture with no button of its own stays", plain);
    Same(kY, false, 178, true, LowerRight, "by its place the right A is the lower one", places);
    Same(kB, false, 189, true, UpperRight, "B the upper one", places);
    Same(kX, false, 74, false, LowerLeft, "X the lower one on the left", places);
    Same(kY, true, 178, true, UpperLeft, "and Y the upper", places);
    Same(kL1, false, 78, false, LeftGrip, "a grip is a grip on any controller", places);
    return 0;
}
