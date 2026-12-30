// The magazine of a gun in a reload by hand, against a small game that makes two loose magazines, drops and seats them, and
// counts its own rounds.
#include "core/hand_magazine.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using enum core::MagazinePlace;
using Step = core::MagazineStep;
using Wish = core::MagazineWish;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "hand magazine: %s\n", why);
    std::exit(1);
}

struct Game {
    core::HandMagazine magazine;
    std::uintptr_t gun = 7;
    std::uint8_t state = 4;
    unsigned capacity = 30, loaded = 30, reserve = 90;
    bool parts = false, by_hand = true, here = true, makes = true, comes_loose = true, loads = true;
    bool bolt = true, only_asked = false, drum = false;
    int fallen = 0, in_hand = 0, racked = 0, restored = 0, loosened = 0, slid = 0, clicked = 0;
    std::vector<Step> steps;

    Game() { magazine.Step({gun, state, loaded, false, true, false, false, true, true}); }  // the gun has been seen before
    Step Tick() {
        const auto step = magazine.Step({gun, state, loaded, !loaded, loaded || reserve, parts, parts && comes_loose, by_hand, here, bolt, only_asked, drum});
        if (step != Step::None) steps.push_back(step);
        switch (step) {
            case Step::Loosen: Check(!parts, "no second pair while one is out"); parts = makes; ++loosened; break;
            case Step::Drop: Check(parts || drum, "only a loose magazine can fall"); ++fallen; break;
            case Step::Take: ++in_hand; break;
            case Step::Back: --in_hand; break;
            case Step::Seat: {
                const auto moved = loads ? std::min(capacity - loaded, reserve) : 0u;
                loaded += moved;
                reserve -= moved;
                parts = false;
                in_hand = 0;
                break;
            }
            case Step::Click: ++clicked; break;
            case Step::Slide: ++slid; break;
            case Step::Rack: ++racked; break;
            case Step::Restore: parts = false; in_hand = 0; ++restored; break;
            case Step::None: break;
        }
        return step;
    }
    void Run(int updates = 8) { while (updates--) Tick(); }
    core::MagazinePlace place() const { return magazine.place(); }
};

void DryReload() {
    Game g;
    g.loaded = 1;
    g.Run();
    Check(g.steps.empty() && g.place() == In, "a gun with rounds in it keeps its magazine");
    g.loaded = 0;
    g.state = 6;
    g.Run();
    Check(g.fallen == 1 && g.place() == Out, "the empty magazine falls by itself after the last round");
    g.state = 4;
    g.Run(500);
    Check(g.fallen == 1 && g.steps.size() == 2, "and only that one, however long the gun waits");
    g.magazine.Ask(Wish::Take);
    g.Run();
    Check(g.in_hand == 1 && g.place() == Hand && g.loaded == 0, "the fresh one is in the hand and the gun still holds nothing");
    g.magazine.Ask(Wish::Seat);
    g.Run();
    Check(g.place() == Bolt && g.loaded == 30 && g.reserve == 60 && !g.racked, "seated, the game has loaded it and the bolt waits");
    g.Run(500);
    Check(g.place() == Bolt && !g.racked && !g.slid, "nobody but the player pulls the bolt");
    for (int i = 1; i <= 2; ++i) {
        g.magazine.Ask(Wish::Click);
        g.Run();
        Check(g.clicked == i && g.place() == Bolt && !g.racked && !g.slid, "each pull of the trigger clicks once and moves nothing");
    }
    g.magazine.Ask(Wish::Pull);
    g.Run();
    Check(g.place() == Bolt && !g.racked && g.slid == 1, "it goes back under the hand and still waits for it");
    g.magazine.Ask(Wish::Bolt);
    g.Run();
    Check(g.place() == In && g.racked == 1 && g.slid == 1 && g.fallen == 1 && !g.restored, "the pull ends the reload");
}

// A pistol: magazine in, ready to fire.
void NoBoltToPull() {
    Game g;
    g.bolt = false;
    g.loaded = 0;
    g.Run();
    g.magazine.Ask(Wish::Take);
    g.Run();
    g.magazine.Ask(Wish::Seat);
    g.Run(100);
    Check(g.place() == In && g.loaded == 30 && g.reserve == 60 && g.fallen == 1 && !g.slid && !g.racked && !g.restored && !g.magazine.failed(),
          "a seated magazine ends the reload");
    Game deaf;
    deaf.bolt = deaf.loads = false;
    deaf.loaded = 0;
    deaf.Run();
    deaf.magazine.Ask(Wish::Take);
    deaf.Run();
    deaf.magazine.Ask(Wish::Seat);
    deaf.Run(100);
    Check(deaf.magazine.failed() && deaf.fallen == 1, "one that the game does not load goes back to the game's own reload");
}

// A revolver has nothing that comes loose. The rest is the same.
void ADrum() {
    Game g;
    g.drum = true;
    g.bolt = g.comes_loose = false;
    g.loaded = 0;
    g.Run(100);
    Check(g.place() == Out && g.steps == std::vector{Step::Drop}, "empty, it waits for the hand with one step and no try to loosen");
    g.magazine.Ask(Wish::Take);
    g.Run(100);
    Check(g.place() == Hand, "the hand takes the next one");
    g.magazine.Ask(Wish::Seat);
    g.Run(100);
    Check(g.place() == In && g.loaded == 30 && !g.magazine.failed() && !g.restored, "and the gun is ready");
    for (int i = 0; i < 6; ++i) {  // more often than a gun may fail to loosen
        g.loaded = 0;
        g.Run();
        Check(g.place() == Out, "each time anew");
        g.magazine.Ask(Wish::Take);
        g.Run();
        g.magazine.Ask(Wish::Seat);
        g.Run();
    }
}

// The switch of the panel: an empty magazine stays, and so does one while the hand brings the next.
void OnlyBLetsItFall() {
    for (const unsigned loaded : {0u, 12u}) {
        Game g;
        g.only_asked = true;
        g.loaded = loaded;
        g.Run(100);
        g.magazine.Ask(Wish::Take);
        g.Run(100);
        g.magazine.Ask(Wish::Seat);
        g.Run(100);
        Check(g.steps.empty() && g.place() == In, "neither the last round nor the hand takes it out");
        g.magazine.Ask(Wish::Back);
        g.magazine.Ask(Wish::Drop);
        g.Run();
        Check(g.fallen == 1 && g.place() == Out, "B does");
        g.magazine.Ask(Wish::Take);
        g.Run();
        g.magazine.Ask(Wish::Seat);
        g.Run();
        Check(g.place() == Bolt && g.loaded == 30, "and the rest is the same reload");
    }
}

void ButtonThenLiftDropsOne() {
    for (const int between : {0, 1, 2, 5, 60}) {
        Game g;
        g.loaded = 12;
        g.magazine.Ask(Wish::Drop);
        g.Run(between);
        g.magazine.Ask(Wish::Take);
        g.Run();
        Check(g.fallen == 1 && g.loosened == 1 && g.place() == Hand, "B and then the lift let one magazine fall");
        g.magazine.Ask(Wish::Drop);
        g.Run();
        Check(g.fallen == 1 && g.place() == Hand, "B with the magazine out does nothing more");
        g.magazine.Ask(Wish::Seat);
        g.Run();
        Check(g.loaded == 30 && g.reserve == 72, "a partly full magazine is topped up by the game");
        g.magazine.Ask(Wish::Bolt);
        g.Run(200);
        Check(g.slid == 1, "a button that lets the bolt go moves it too");
        Check(g.fallen == 1 && g.place() == In, "no second magazine falls after the bolt either");
    }
    Game g;  // B is down while the last round leaves
    g.loaded = 1;
    g.magazine.Ask(Wish::Drop);
    g.loaded = 0;
    g.Run(100);
    Check(g.fallen == 1 && g.loosened == 1, "the last round and B at once let one magazine fall");
}

void LiftAloneAndSecondThoughts() {
    Game g;
    g.loaded = 5;
    g.magazine.Ask(Wish::Take);
    g.Run();
    Check(g.fallen == 1 && g.place() == Hand, "a hand that lifts the fresh one lets the old one fall first");
    g.magazine.Ask(Wish::Back);
    g.Run();
    Check(g.place() == Out && !g.in_hand && !g.restored, "opened away from the gun, it is back at the hip and the gun stays open");
    g.magazine.Ask(Wish::Seat);
    g.Run();
    Check(g.place() == Out && g.loaded == 5, "an empty hand seats nothing");
    g.magazine.Ask(Wish::Take);
    g.magazine.Ask(Wish::Seat);
    g.magazine.Ask(Wish::Back);
    g.Run();
    Check(g.place() == Bolt && g.loaded == 30 && g.fallen == 1, "a quick hand seats it even before the game has shown it");
    g.magazine.Ask(Wish::Take);
    g.magazine.Ask(Wish::Drop);
    g.magazine.Ask(Wish::Bolt);
    g.Run(100);
    Check(g.place() == In && g.fallen == 1, "what was asked before the bolt does not start another reload");
}

void NoRoundsLeft() {
    Game g;
    g.loaded = 0;
    g.reserve = 0;
    g.Run();
    g.magazine.Ask(Wish::Take);
    g.Run();
    Check(g.fallen == 1 && g.place() == Out && !g.in_hand, "with nothing in reserve the hip has none to give");
    g.reserve = 20;
    g.magazine.Ask(Wish::Take);
    g.Run();
    g.magazine.Ask(Wish::Seat);
    g.Run();
    Check(g.loaded == 20 && !g.reserve && g.fallen == 1, "rounds found later are loaded without another empty");

    Game last;  // rounds in the gun and none in reserve: they must not be lost with the magazine
    last.loaded = 9;
    last.reserve = 0;
    last.magazine.Ask(Wish::Drop);
    last.Run();
    last.magazine.Ask(Wish::Take);
    last.Run();
    last.magazine.Ask(Wish::Seat);
    last.Run();
    last.magazine.Ask(Wish::Bolt);
    last.Run();
    Check(last.place() == In && last.loaded == 9, "the last rounds go back into the gun");
}

void TheGameInterrupts() {
    for (const std::uint8_t state : {std::uint8_t{0}, std::uint8_t{1}, std::uint8_t{9}}) {
        for (const bool in_hand : {false, true}) {
            Game g;
            g.magazine.Ask(in_hand ? Wish::Take : Wish::Drop);
            g.Run();
            g.state = state;
            g.Run();
            Check(g.restored == 1 && !g.parts && g.place() == In, "a gun that is put away or drawn is whole again");
            g.state = 2;
            g.Run(100);
            Check(g.fallen == 1 && g.place() == In, "and it has forgotten the reload");
        }
    }
    {
        Game g;
        g.loaded = 0;
        g.Run();
        g.state = 8;  // a reload of the game's own, which makes its own pair
        g.Run();
        Check(!g.restored && g.place() == In, "the pieces of the game's own reload are left alone");
        g.parts = false;
        g.loaded = 30;
        g.state = 4;
        g.Run(100);
        Check(g.steps.size() == 2, "and nothing falls after it");
    }
    {
        Game g;
        g.magazine.Ask(Wish::Drop);
        g.Run();
        g.parts = false;  // the weapon went away and the game took both pieces with it
        g.Run(100);
        Check(g.place() == In && !g.restored && g.fallen == 1, "pieces that the game took are gone");
    }
    {
        Game g;
        g.magazine.Ask(Wish::Take);
        g.Run();
        g.gun = 8;
        g.parts = false;
        g.Run();
        Check(g.place() == In && g.magazine.gun() == 8 && !g.restored, "another gun starts whole");
    }
    {
        Game g;
        g.loaded = 3;
        g.magazine.Ask(Wish::Drop);
        g.Run();
        g.loaded = 30;
        g.Run();
        Check(g.restored == 1 && g.place() == In, "a gun that something else loaded is whole again");
    }
    {
        Game g;
        g.loaded = 0;
        g.here = false;
        g.Run(100);
        Check(g.steps.empty(), "without hands nothing begins");
        g.here = true;
        g.Run();
        g.here = false;  // a menu, or a lost hand
        g.Run(100);
        Check(g.place() == Out && !g.restored, "a moment without hands leaves the reload as it is");
        g.by_hand = false;  // the headset has gone, or the player chose the automatic reload
        g.Run();
        Check(g.restored == 1 && g.place() == In, "without a player who reloads by hand the gun is whole again");
        g.Run(100);
        Check(g.steps.size() == 3, "and the game keeps its own reload");
    }
    for (const std::uint8_t state : {std::uint8_t{5}, std::uint8_t{7}, std::uint8_t{10}}) {
        Game g;
        g.magazine.Ask(Wish::Take);
        g.Run();
        g.state = state;
        g.Run();
        Check(g.place() == Hand && !g.restored, "a guard or a hit does not take the magazine out of the hand");
    }
}

void LeaveNativeReloadAlone() {
    for (const bool drum : {false, true}) {
        Game g;
        g.loaded = 0;
        g.by_hand = false;
        g.drum = drum;
        g.magazine.Ask(Wish::Drop);
        g.Run(100);
        Check(g.steps.empty() && !g.magazine.failed() && g.place() == In, "a dry native gun never drops a magazine");
        g.loaded = 3;
        g.by_hand = true;
        g.Run();
        Check(g.steps.empty(), "an old request cannot drop a magazine when manual reload returns");
    }
    for (const bool taken : {false, true}) {
        Game g;
        g.loaded = 0;
        g.Run();
        g.by_hand = false;
        g.parts = !taken;
        g.Run(100);
        Check(g.restored == (taken ? 0 : 1) && g.loosened == 1 && g.fallen == 1 && !g.magazine.failed() && g.place() == In,
              "switching reload mode while dry returns the loose pieces once, only if still present");
    }
}

void AGunThatDoesNotFollow() {
    Game none;
    none.loaded = 0;
    none.makes = false;
    none.Run(200);
    Check(none.magazine.failed() && none.loosened == 3 && !none.fallen, "a gun that makes no loose magazine is asked three times at most");
    Game stuck;
    stuck.loaded = 0;
    stuck.comes_loose = false;
    stuck.Run(200);
    Check(stuck.magazine.failed() && !stuck.parts && !stuck.fallen, "a magazine that never reaches the gun is taken back");
    Game empty;
    empty.loaded = 0;
    empty.loads = false;
    empty.Run();
    empty.magazine.Ask(Wish::Take);
    empty.magazine.Ask(Wish::Seat);
    empty.Run(100);
    Check(empty.magazine.failed() && empty.place() == In && empty.fallen == 1, "a magazine that loads nothing gives the gun back to the game");
    empty.gun = 9;
    empty.loads = true;
    empty.Run();
    Check(!empty.magazine.failed() && empty.fallen == 2, "the next gun gets its own chance");
}

void LeftoversOfAStoppedMod() {
    Game g;
    g.parts = true;
    g.Run(20);
    Check(!g.restored, "pieces of a moment ago may still be the game's");
    g.Run(20);
    Check(g.restored == 1 && !g.parts, "pieces that stay are put back once");
}

}  // namespace

int main() {
    DryReload();
    NoBoltToPull();
    ADrum();
    OnlyBLetsItFall();
    ButtonThenLiftDropsOne();
    LiftAloneAndSecondThoughts();
    NoRoundsLeft();
    TheGameInterrupts();
    LeaveNativeReloadAlone();
    AGunThatDoesNotFollow();
    LeftoversOfAStoppedMod();
}
