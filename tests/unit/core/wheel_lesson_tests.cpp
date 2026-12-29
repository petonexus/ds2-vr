#include "core/wheel_tutorial.h"

#include <cstdio>
#include <cstdlib>

namespace {
using enum core::WheelCue;

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "wheel tutorial: %s\n", what);
    std::exit(1);
}

struct Session {
    core::WheelTutorial lesson;
    core::WheelMoment input{.safe = true, .free = true};
    std::uint64_t now = 100;
    int stage = 0;

    core::WheelCue Step(unsigned ms = 50, bool drawn = true) {
        now += ms;
        stage = lesson.Follow(stage, input, now);
        input.chosen = false;
        if (drawn) lesson.Drew(now);
        return lesson.cue();
    }
    core::WheelCue Wait(unsigned ms, bool drawn = true) {
        for (unsigned i = 0; i < ms; i += 50) Step(50, drawn);
        return lesson.cue();
    }
};

void QuietStart() {
    Session s;
    s.input.safe = false;
    Check(s.Wait(10000) == Hidden, "nothing in a scene, fight, menu or vehicle");
    s.input.safe = true;
    s.input.free = false;
    Check(s.Wait(5000) == Hidden, "do not ask a busy hand to show the watch");
    s.input.free = true;
    Check(s.Step() == Hidden && s.Wait(3000) == Look, "start after a quiet interval on foot");
    s.input.safe = false;
    Check(s.Step() == Hidden, "danger hides a card immediately");
    s.input.safe = true;
    Check(s.Step() == Hidden && s.Wait(3000) == Look, "wait for calm again");
    Check(s.Wait(10000) == Hidden && s.stage == 1, "the invitation is brief, ignoring it does not claim success");
    Session later;
    later.stage = s.stage;
    Check(later.Wait(5000) == Hidden, "do not repeat the invitation every session");
    later.input.wrist = true;
    Check(later.Step() == Directions, "the watch still teaches the next gesture");
    later.input.wrist = false;
    later.stage = 0;
    Check(later.Wait(3000) == Look, "replay without having chosen a single item");
    s.input.wrist = true;
    Check(s.Step() == Directions, "late glances still get directions");
    s.input.next_page = true;
    Check(s.Step() == DirectionsPage, "a page turn wins over Actions");
    s.input.next_page = false;
    s.input.ready = false;
    Check(s.Step() == Release, "unavailable hands or a held stick need a release first");
    s.input.ready = true;
    s.input.wheel = Center;
    Check(s.Step() == Center, "show how to release the opening push");
    s.input.wheel = Point;
    Check(s.Step() == Point, "point after the stick returns");
    s.input.wheel = Confirm;
    Check(s.Step() == Confirm, "confirm after highlighting");
    s.input.wheel = Hidden;
    s.input.wrist = false;
    Check(s.Step() != Quick && s.stage == 1, "cancelling never claims a selection");
}

void Progress() {
    Session s;
    s.input.chosen = true;
    s.input.free = false;
    Check(s.Step() == Hidden && s.stage == 2, "a choice before the invitation skips ahead immediately");
    s.input.safe = false;
    Check(s.Wait(5000) == Hidden, "no quick switch hint in combat");
    s.input.safe = true;
    Check(s.Wait(3500, false) == Quick, "a weapon may already be held for this reminder");
    Check(s.Wait(10000, false) == Quick && s.stage == 2, "do not time out a card never submitted");
    Check(s.Wait(10000) == Hidden && s.stage == 3, "one reminder, no forced weapon swap");
    s.input.wrist = true;
    Check(s.Step() == Hidden, "a finished or skipped tutorial stays hidden");
    s.stage = 0;
    Check(s.Step() == Directions, "replay works while the game stays open");
    s.input.wrist = false;
    s.input.free = true;
    Check(s.Wait(3000) == Look, "the initial card can be shown again");
    s.input.chosen = true;
    s.Step();
    s.stage = 3;
    Check(s.Wait(5000) == Hidden && s.stage == 3, "skip while a reminder is due");
    s.stage = 2;
    Check(s.Wait(3000) == Quick, "a pending reminder can resume on a later launch");
    s.input.disabled = true;
    Check(s.Step() == Hidden && s.Wait(10000) == Hidden && s.stage == 2, "Never disables the tutorial without changing progress");
}
}  // namespace

int main() {
    QuietStart();
    Progress();
}
