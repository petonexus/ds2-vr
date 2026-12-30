// The player's room falls back to the flat screen, by the player's setting and by itself, and never keeps the player in a picture that says nothing.
#include "ds2/room_way.h"

#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "room way: %s\n", why);
    std::exit(1);
}

struct Rig {
    ds2::RoomWay way;
    ds2::RoomWay::Frame frame{.wanted = true, .in_room = true, .free = true, .place = std::uint8_t{0}, .marks = std::uint8_t{8}, .now = 1000};
    // What was open a frame ago is what the player sees now.
    bool Step(unsigned ms = 33) {
        frame.now += ms;
        return frame.shown = way.Follow(frame);
    }
    std::string_view flat() const { return way.flat(); }
    bool For(unsigned ms) {
        bool open = false;
        for (unsigned t = 0; t < ms; t += 33) open = Step();
        return open;
    }
};

void BySetting() {
    Rig rig;
    Check(rig.Step() && std::string_view(rig.way.flat()).empty(), "wanted, the places are let through");
    rig.frame.wanted = false;
    Check(!rig.Step() && std::string_view(rig.way.flat()).empty(), "the setting off takes the flat screen back at once, which is no fault to report");
    rig.frame.place = 3;
    Check(!rig.For(5000), "and it stays at the next place");
    rig.frame.wanted = true;
    Check(rig.Step(), "on again, at once too");
    rig.frame.in_room = false;
    Check(!rig.Step(), "outside there is nothing to let through");
}

void Covered() {
    Rig rig;
    rig.frame.covered = true;
    Check(rig.For(1400), "a moment without the marks is no fault");
    rig.frame.covered = false;
    rig.Step();
    rig.frame.covered = true;
    Check(rig.For(1400), "and each is counted by itself");
    Check(!rig.For(300) && std::string_view(rig.way.flat()) != "", "marks that do not come back leave the flat screen");
    rig.frame.covered = false;  // the flat screen covers nothing
    Check(!rig.For(5000), "for as long as that place lasts");
    rig.frame.place.reset();
    Check(!rig.Step(), "and while the body walks");
    rig.frame.place = 0;
    Check(!rig.Step(), "also when it only comes back to the same one");
    rig.frame.place = 4;
    Check(rig.Step(), "the next place gets another try");
    rig.frame.covered = true;
    Check(!rig.For(2000), "and falls back the same way");
    rig.frame.wanted = false;
    rig.Step();
    rig.frame.wanted = true;
    Check(rig.For(1000), "the setting off and on is another try at the same place");
}

void StandsStill() {
    Rig rig;
    rig.frame.covered = true;
    rig.Step();
    rig.Step();
    Check(rig.Step(4000), "a game that loads for seconds covers nothing");
}

// After the terminal closes, the room returns before its markers.
void AfterAMenu() {
    Rig rig;
    Check(rig.For(3000), "first person at the place");
    rig.frame.free = false, rig.frame.marks = 0;
    Check(!rig.For(15'000), "the terminal has the picture");
    rig.frame.free = true;
    Check(!rig.Step() && !rig.flat().empty(), "closed, first person waits for the marks, and says so");
    Check(!rig.For(60'000), "however long that takes: the flat screen always works there");
    rig.frame.marks = 8;
    Check(rig.Step() && rig.flat().empty() && !rig.way.losses(), "and begins with them");
    rig.frame.place.reset(), rig.frame.marks = 0;
    rig.For(5000);
    rig.frame.place = 0;
    Check(!rig.Step(), "a place that begins waits for them too");
    rig.frame.marks = 8;
    Check(rig.Step(), "and begins with them as well");
}

void Lost() {
    Rig rig;
    rig.For(3000);
    rig.frame.marks = 0;
    Check(rig.For(2000), "marks may be gone for a moment");
    rig.frame.marks = 8;
    Check(rig.For(60'000) && !rig.way.losses(), "and are back");
    rig.frame.marks = 0;
    rig.For(2700);
    Check(!rig.frame.shown && rig.way.losses() == 1, "marks that stay away in first person give the flat screen the place");
    Check(!rig.For(1100), "which keeps it until they are there");
    rig.frame.marks = 8;
    Check(rig.For(5000) && rig.flat().empty(), "and first person gets another try");
    rig.frame.marks = 0;
    rig.For(2700);
    rig.frame.marks = 8;
    Check(!rig.For(60'000) && rig.way.losses() == 2 && !rig.flat().empty(), "lost again so soon, the flat screen keeps the place");
    rig.frame.place = 3;
    Check(rig.Step(), "up to the next one");
    rig.frame.marks = 0;
    rig.For(2700);
    rig.frame.marks = 8;
    Check(rig.For(40'000), "which has a try of its own");
    rig.frame.marks = 0;
    rig.For(2700);
    rig.frame.marks = 8;
    Check(rig.Step(), "and much later one more");
}

void Speech() {
    Rig rig;
    rig.For(1000);
    rig.frame.marks = 0, rig.frame.held = true;
    Check(rig.For(15'000), "while somebody speaks the marks are gone, and first person stays");
    rig.frame.held = false;
    Check(rig.For(2000), "the game waits for a second after that");
    rig.frame.marks = 8;
    Check(rig.Step() && !rig.way.losses(), "and has them back");
    rig.frame.marks = 0, rig.frame.held = true;
    Check(!rig.For(21'000) && rig.way.losses() == 1, "a speech that never ends does not hold the player for ever");
}

void WhileActing() {
    Rig rig;
    Check(rig.Step(), "the room is already open");
    rig.frame.acting = true;
    rig.frame.covered = true;
    rig.frame.marks = 0;
    Check(rig.For(39'000) && !rig.way.losses(), "a stationary action needs no marks while the player's hands are busy");
    rig.frame.acting = false;
    rig.frame.covered = false;
    rig.frame.marks = 8;
    Check(rig.Step(), "the choices are usable on the first frame back");
    rig.frame.marks = 0;
    Check(!rig.For(3000) && rig.way.losses() == 1, "a missing interface after the action still gives the screen back");
    rig.frame.acting = true;
    Check(!rig.Step(), "a late action alone cannot open a closed room");
    Rig menu;
    menu.Step();
    menu.frame.acting = true;
    menu.frame.free = false;
    Check(!menu.Step(), "a menu or scene takes the picture back at once");
    menu.frame.free = true;
    Check(!menu.Step(), "the action cannot restart behind the menu");
}

void WithoutMarks() {
    Rig rig;
    rig.frame.place = 9, rig.frame.marks = 0;
    Check(!rig.For(3000), "a place that nobody has seen marks at waits too");
    Check(rig.For(1500) && rig.For(60'000) && !rig.way.losses(), "but not for ever, and none are missed there");
    rig.frame.marks = 2;
    rig.Step();
    rig.frame.marks = 0;
    rig.For(2700);
    Check(rig.way.losses() == 1, "until it had some");
    Rig blind;
    blind.frame.marks.reset();
    Check(!blind.For(3000) && blind.For(60'000) && !blind.way.losses(), "nor does a part of the interface that cannot be read keep first person away");
    Rig load;
    load.Step();
    load.frame.marks = 0;
    load.Step();
    Check(load.Step(4000), "a game that loads for seconds has lost nothing");
}

}  // namespace

int main() {
    BySetting();
    Covered();
    StandsStill();
    AfterAMenu();
    Lost();
    Speech();
    WhileActing();
    WithoutMarks();
    return 0;
}
