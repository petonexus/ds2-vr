// The trigger while he looks far (#154): it marks, the circle stays, and everything else closes it as before.
#include "core/far_mark.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>

#include "core/far_view.h"

namespace {

using namespace core;
using enum MarkOffer;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "far mark: %s\n", why);
    std::exit(1);
}

// The two rules together, as ds2/scope.h runs them.
struct Rig {
    FarView view;
    FarMark mark;
    std::uint64_t now = 1000;
    std::optional<bool> trigger = false;
    bool other = false, walks = false;
    MarkOffer offer = Ready;
    int marks = 0, refusals = 0;
    bool muted = false;  // the trigger reaches nothing else

    bool Run(unsigned ms) {
        for (unsigned t = 0; t < ms; t += 11) {
            now += 11;
            marks += mark.Follow(now, view.chosen(), trigger, offer);
            refusals += mark.refused();
            view.Follow(std::nullopt, {}, true, other || (trigger == true && !mark.holds()), walks, now);
            muted = view.mutes() || mark.holds();
        }
        return view.open();
    }
    void Open() {
        view.Choose();
        Check(Run(33), "the circle opens from the wheel");
    }
    int Pull(unsigned ms = 100) {
        const int before = marks;
        trigger = true;
        Run(ms);
        trigger = false;
        Run(33);
        return marks - before;
    }
};

}  // namespace

int main() {
    {
        Rig r;
        r.Open();
        r.Run(300);
        Check(r.Pull(2000) == 1 && r.view.open(), "a pull marks once, however long it is held, and the circle stays");
        r.Run(250);
        Check(r.Pull() == 1 && r.view.open(), "and the next one marks again");
        r.other = true;
        Check(!r.Run(11), "any other control closes it");
    }
    {
        Rig r;
        r.trigger = true;  // the hand that chose it in the wheel is still a fist
        r.Open();
        Check(r.Run(1000) && !r.marks, "a trigger that was down before marks nothing");
        r.trigger = false;
        r.Run(150);
        Check(!r.Pull() && r.view.open(), "nor one released for less than 200 ms, and it closes nothing");
        r.Run(250);
        Check(r.Pull() == 1, "after that it may");
    }
    {
        Rig r;
        r.Open();
        r.Run(300);
        r.offer = Refused;
        Check(!r.Pull() && r.refusals == 1 && r.view.open(), "the sky takes no mark: he feels it, and the circle stays");
        r.Run(300);
        r.offer = None;  // it cannot be read, or X would ride, rest or use
        Check(!r.Pull() && !r.view.open(), "without the game's offer the trigger closes the circle, as before, and presses nothing");
    }
    {
        Rig r;
        r.Open();
        r.Run(300);
        r.trigger = true;
        r.Run(50);
        r.offer = None;
        Check(r.Run(200), "the offer goes while he still holds the pull: it stays the mark's");
        r.walks = true;
        Check(!r.Run(11) && r.muted, "a step closes the circle, but the held trigger is nobody else's");
        r.Run(300);
        Check(r.muted, "until he lets it go");
        r.trigger = false;
        r.Run(22);
        Check(!r.muted, "then it is his again");
    }
    {
        Rig r;
        r.Open();
        r.Run(300);
        r.trigger = std::nullopt;  // the controller is gone for a moment
        r.Run(50);
        r.trigger = true;
        r.Run(100);
        Check(!r.marks, "a trigger that comes back pulled was not seen released, so it marks nothing");
    }
    {
        Rig r;
        r.Open();
        r.Run(300);
        r.Pull();
        Check(!r.mark.shows(r.now), "in the circle the game's marks have no place");
        r.other = true;
        r.Run(22);
        r.other = false;
        Check(r.mark.shows(r.now), "the circle that marked has closed: the game's marks show");
        r.Run(FarMark::kShowMs - 200);
        Check(r.mark.shows(r.now), "for long enough to find his own");
        r.Run(300);
        Check(!r.mark.shows(r.now), "and then they go by themselves");
        r.Open();
        r.Run(300);
        r.other = true;
        r.Run(22);
        Check(!r.mark.shows(r.now), "a circle that marked nothing shows none, also after one that did");
    }
    {
        Rig r;
        r.Open();
        r.Run(300);
        r.Pull();
        r.other = true;
        r.Run(22);
        r.other = false;
        r.Open();
        Check(!r.mark.shows(r.now), "a circle that opens again takes them away at once");
    }
    {
        Rig r;
        Check(!r.Pull() && !r.view.open() && !r.muted, "with no circle the trigger is what it always was");
    }
    static_assert(FarMark::kPress.confirmed() && FarMark::kPress.ms < 400, "a press of 400 ms is another command of the game's");
    static_assert(FarMark::kPress.buttons == kPadX);
    std::puts("far mark: ok");
}
