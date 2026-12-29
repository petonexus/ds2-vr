// Both hands choose the length of the ladder: one press for each change, and never past the length that they asked for.
#include "core/ladder_length.h"

#include <cstdio>
#include <cstdlib>

namespace {

using core::LadderLength;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ladder length: %s\n", why);
    std::exit(1);
}

// The hands, and a game that swaps the length some time after its button has gone down.
struct Rig {
    LadderLength length;
    float span = .4f;  // metres between the hands
    std::array<float, 2> grips{1, 1};
    std::array<bool, 2> seen{true, true};
    bool long_one = false, says = true;
    int charges = 2, delay = 200;  // the long one needs two of them
    std::uint64_t now = 1000, swaps_at = 0;
    int presses = 0, frames = 0;
    bool down = false;

    void Step() {
        if (swaps_at && now >= swaps_at) {
            if (long_one || charges >= 2) long_one = !long_one;
            swaps_at = 0;
        }
        LadderLength::Sample sample{now, {}, grips, says ? std::optional(long_one) : std::nullopt};
        if (seen[0]) sample.hands[0] = core::Vec3{-span / 2, 1.2f, -.4f};
        if (seen[1]) sample.hands[1] = core::Vec3{span / 2, 1.2f, -.4f};
        const bool is = length.Follow(sample);
        if (is && !down) {
            ++presses;
            swaps_at = now + delay;
        }
        frames += is;
        down = is;
        now += 10;
    }
    void Run(int ms) { for (int t = 0; t < ms; t += 10) Step(); }
    // The hands go to this distance in `ms`.
    void To(float metres, int ms = 300) {
        const float from = span;
        const int steps = ms / 10;
        for (int i = 1; i <= steps; ++i) {
            span = from + (metres - from) * static_cast<float>(i) / static_cast<float>(steps);
            Step();
        }
    }
};

void Chooses() {
    Rig rig;
    rig.Run(200);
    rig.To(.5f);
    Check(!rig.presses, "10 cm apart ask for nothing");
    rig.To(.6f);
    Check(rig.presses == 1, "20 cm apart press the button");
    rig.Run(2000);
    Check(rig.presses == 1 && rig.frames == 15 && rig.long_one, "once, for 150 ms, and the long one is there");
    rig.To(1.1f);
    rig.Run(2000);
    Check(rig.presses == 1, "farther apart asks for the same length");
    rig.To(1.0f);
    rig.Run(500);
    Check(rig.presses == 1, "10 cm back are no change of mind");
    rig.To(.9f);
    rig.Run(2000);
    Check(rig.presses == 2 && !rig.long_one, "20 cm together ask for the short one");
    rig.To(.3f);
    rig.Run(2000);
    Check(rig.presses == 2, "and nearer together for no other");
}

void AlreadyThere() {
    Rig rig;
    rig.long_one = true;
    rig.Run(200);
    rig.To(.7f);
    rig.Run(2000);
    Check(!rig.presses, "hands that ask for the length that is there press nothing");
    rig.long_one = false;  // by the button on the controller
    rig.Run(2000);
    Check(!rig.presses, "and take back no press of the finger");
}

// Hands that tremble by 2 cm right where a step ends.
void Trembles() {
    Rig rig;
    rig.Run(200);
    for (int i = 0; i < 400; ++i) {
        rig.span = .55f + (i % 2 ? .02f : -.02f);
        rig.Step();
    }
    Check(rig.presses == 1 && rig.long_one, "a trembling hand swaps the length once");
}

// The hands change their mind before the game has answered.
void Waits() {
    Rig rig;
    rig.delay = 600;
    rig.Run(200);
    rig.To(.6f);
    Check(rig.presses == 1 && !rig.long_one, "asked for the long one");
    rig.To(.4f, 200);
    Check(rig.presses == 1 && !rig.long_one, "no second press while the game has not answered");
    rig.Run(3000);
    Check(rig.presses == 2 && !rig.long_one, "then one back to the short one that they asked for last");
}

void Refused() {
    Rig rig;
    rig.charges = 1;
    rig.Run(200);
    rig.To(.6f);
    rig.Run(5000);
    Check(rig.presses == 1 && !rig.long_one, "a kit with one charge is asked once and left alone");
    rig.To(.4f);
    rig.Run(2000);
    Check(rig.presses == 1, "the short one is there already");
    rig.charges = 2;
    rig.To(.6f);
    rig.Run(2000);
    Check(rig.presses == 2 && rig.long_one, "a new pull asks again");
}

void OnlyClosed() {
    for (int kind = 0; kind < 3; ++kind) {
        Rig rig;
        if (kind == 0) rig.grips[0] = 0;
        if (kind == 1) rig.grips[1] = .5f;
        if (kind == 2) rig.seen[1] = false;
        rig.Run(200);
        rig.To(.9f);
        rig.Run(500);
        Check(!rig.presses, "both hands have to be closed and in sight");
        rig.grips = {1, 1};
        rig.seen = {true, true};
        rig.Run(500);
        Check(!rig.presses, "and what counts is the way since they closed");
        rig.To(1.1f);
        rig.Run(500);
        Check(rig.presses == 1, "from there they ask");
    }
    Rig slack;
    slack.Run(200);
    slack.grips = {.5f, .5f};
    slack.To(.6f);
    Check(slack.presses == 1, "a grip that slackens a little still holds");
    Rig silent;
    silent.says = false;
    silent.Run(200);
    silent.To(.6f);
    silent.Run(1000);
    Check(!silent.presses, "with no word of the game on the length nothing is pressed");
    silent.says = true;
    silent.Run(500);
    Check(silent.presses == 1 && silent.long_one, "it is once the game says which one is there");
    Rig ends;
    ends.Run(200);
    ends.To(.6f, 100);
    ends.length.Cancel();
    Check(ends.presses == 1 && !ends.length.Follow({ends.now, {}, {}, false}), "with the preview gone the button is up at once");
}

}  // namespace

int main() {
    Chooses();
    AlreadyThere();
    Trembles();
    Waits();
    Refused();
    OnlyClosed();
    std::puts("both hands choose the length of the ladder");
}
