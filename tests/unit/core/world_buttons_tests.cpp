// The controllers' buttons in the world on foot: the right thumb picks up, cancels and jumps while the left one walks, and a
// menu keeps the Xbox layout. Nothing pressed for one is pressed again for the other.
#include "core/world_buttons.h"

#include <cstdio>
#include <cstdlib>

namespace {

using namespace core;

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "world buttons: %s\n", what);
    std::exit(1);
}

std::uint16_t Out(WorldButtons& buttons, std::uint64_t now, bool world, std::uint16_t held, bool scan = false) {
    PadKeys keys{held, 0, 0};
    buttons.Apply(now, world, scan, keys);
    return keys.buttons;
}

void Faces() {
    WorldButtons b;
    Check(Out(b, 0, true, 0) == 0, "nothing held, nothing sent");
    Check(Out(b, 10, true, kPadB) == kPadB, "right B is B");
    Check(Out(b, 20, true, 0) == 0 && Out(b, 30, true, kPadRightStick) == kPadA, "the right stick's click is A, the jump");
    Check(Out(b, 40, true, 0) == 0 && Out(b, 50, true, kPadX) == kPadX, "left X is X");
    Check(Out(b, 60, true, kPadLeftStick | kPadStart | kPadRightShoulder | kPadUp) == (kPadLeftStick | kPadStart | kPadRightShoulder | kPadUp),
          "the sprint, Start, the crouch and the D-pad go through as they are");
}

void RightA() {
    WorldButtons b;
    Out(b, 0, true, 0);  // the world begins with nothing held
    Check(Out(b, 1000, true, kPadA) == kPadY, "right A is the game's Y");
    Check(Out(b, 1000 + kTapMs - 1, true, kPadA) == kPadY, "for a tap");
    Check(Out(b, 1000 + kTapMs, true, kPadA) == 0, "and no longer: held on it opens no cargo menu and takes no backpack off");
    Check(Out(b, 3000, true, kPadA) == 0, "however long it stays down");
    Check(Out(b, 3010, true, 0) == 0 && Out(b, 3020, true, kPadA) == kPadY, "let go and pressed again, it taps again");
}

void LeftY() {
    WorldButtons b;
    Out(b, 0, true, 0);  // the world begins with nothing held
    Check(Out(b, 1, true, kPadY) == 0, "left Y sends nothing while it may still be a tap");
    Check(Out(b, kTapMs - 1, true, 0) == kPadRight, "let go soon, it draws the weapon: a press of the D-pad right");
    Check(Out(b, kTapMs - 1 + kPulseMs - 1, true, 0) == kPadRight && Out(b, kTapMs - 1 + kPulseMs, true, 0) == 0,
          "as long as a press of the scanner");
    Out(b, 1000, true, 0);
    Out(b, 1010, true, kPadY);
    Check(Out(b, 1010 + kTapMs + 1, true, 0) == 0, "let go after the tap and before the hold, it draws nothing");
    Check(Out(b, 2000, true, kPadY) == 0 && Out(b, 2000 + kHoldMs, true, kPadY) == kPadY, "held past the tap it is the game's Y, held");
    Check(Out(b, 5000, true, kPadY) == kPadY, "for as long as it is held: the backpack comes off");
    Check(Out(b, 5010, true, 0) == 0, "and let go after a hold it draws nothing");
}

void Scanner() {
    WorldButtons b;
    Check(Out(b, 0, true, 0, true) == kScanButton, "the right hand at the right side of the head presses the scanner");
    Check(Out(b, kPulseMs - 1, true, 0) == kScanButton && Out(b, kPulseMs, true, 0) == 0, "for a short press");
    Check(Out(b, 1000, false, 0, true) == 0, "but not in a menu");
}

void Begins() {
    WorldButtons b;
    Check(Out(b, 0, true, kPadA) == 0, "a button held as the world begins is not pressed");
    Check(Out(b, 10, true, 0) == 0 && Out(b, 20, true, kPadA) == kPadY, "until it is let go and pressed");
}

void AcrossSwitches() {
    WorldButtons b;
    Out(b, 0, true, 0);
    Out(b, 10, true, kPadY);
    Check(Out(b, 20, true, 0) == kPadRight, "a tap of left Y presses the D-pad right, which draws the weapon");
    Check(Out(b, 30, false, 0) == 0, "and the press ends when a menu comes");
    Check(Out(b, 40, true, 0) == 0, "and does not come back with the world");

    Out(b, 2000, true, kPadY);
    Out(b, 2010, false, kPadY);  // a menu for a moment, as when the head is given back
    Check(Out(b, 2020, true, kPadY) == 0, "a left Y held across the moment does nothing");
    Check(Out(b, 2030, true, 0) == 0 && Out(b, 2040, true, 0) == 0, "and let go after it draws nothing");

    Check(Out(b, 3000, true, 0, true) == kScanButton, "the scanner is pressed in the world");
    Check(Out(b, 3010, false, 0) == 0, "and its press ends when a menu comes");
    Check(Out(b, 3020, true, 0) == 0, "and does not come back with the world");
}

void Menus() {
    WorldButtons b;
    const std::uint16_t all = kPadA | kPadB | kPadX | kPadY | kPadRightStick;
    Out(b, 0, false, 0);
    Check(Out(b, 10, false, all) == all, "a menu keeps the Xbox layout");
}

void Switches() {
    WorldButtons b;
    Out(b, 0, true, 0);  // the world begins with nothing held
    Check(Out(b, 1, true, kPadA) == kPadY, "right A picks up in the world");
    Check(Out(b, 10, false, kPadA) == 0, "held into a menu it is not the menu's A: it confirms nothing");
    Check(Out(b, 20, false, kPadA) == 0, "not while it stays down");
    Check(Out(b, 30, false, 0) == 0 && Out(b, 40, false, kPadA) == kPadA, "a new press is the menu's A");
    Check(Out(b, 50, true, kPadA) == 0, "and held back into the world it picks nothing up");
    Check(Out(b, 60, true, 0) == 0 && Out(b, 70, true, kPadA) == kPadY, "until it is pressed again");
    Out(b, 80, true, kPadY);
    Check(Out(b, 90, false, 0) == 0, "a left Y cut short by a menu presses nothing in it");
}

// The hand that has closed on a truck or a terminal is still closed when the game shows its own picture.
void Grips() {
    for (const std::uint16_t grip : {kPadLeftShoulder, kPadRightShoulder}) {
        WorldButtons b;
        Out(b, 0, true, 0);  // on foot the grips are no buttons
        Check(Out(b, 10, false, grip) == 0 && Out(b, 20, false, grip) == 0, "a hand that is still closed as the world ends turns no page");
        Check(Out(b, 30, false, 0) == 0 && Out(b, 40, false, grip) == grip, "one that closes in the menu does");
    }
    WorldButtons b;
    Out(b, 0, false, 0);
    Check(Out(b, 10, true, kPadRightShoulder) == kPadRightShoulder, "a stick that is down as the world comes back still crouches");
}

}  // namespace

int main() {
    Grips();
    Faces();
    RightA();
    LeftY();
    Scanner();
    Begins();
    AcrossSwitches();
    Menus();
    Switches();
}