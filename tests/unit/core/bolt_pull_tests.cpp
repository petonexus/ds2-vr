// The left hand that pulls the bolt, at the frame rates of the headsets.
#include "core/bolt_pull.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "bolt pull: %s\n", why);
    std::exit(1);
}

struct Hands {
    core::BoltPull bolt;
    int frame = 11, pulls = 0, ticks = 0;
    std::uint64_t now = 1000;
    core::Pose gun{{.70710678f, 0, 0, .70710678f}, {.12f, 1.4f, -.35f}};  // the barrel ahead
    float grip = 0, along = .1f, across = -.06f;
    bool seen = true, bound = true;
    std::vector<float> felt;

    void Frame() {
        now += frame;
        core::GripSample s{now};
        const auto barrel = core::Rotate(gun.orientation, {0, -1, 0}), side = core::Rotate(gun.orientation, {1, 0, 0});
        if (seen) s.grips[0] = core::Pose{{}, gun.position + barrel * along + side * across};
        s.grips[1] = gun;
        s.curls[0].grip = grip;
        pulls += bolt.Pull(now, s, bound);
        ticks += bolt.TakeBack();
        if (const auto tap = bolt.TakeTick(); tap.ms) felt.push_back(tap.amplitude);
    }
    void To(float target, int ms) {
        const float from = along;
        const int frames = std::max(1, ms / frame);
        for (int i = 1; i <= frames; ++i) {
            along = from + (target - from) * float(i) / float(frames);
            Frame();
        }
    }
    void Hold(float pressure, int ms) {
        grip = pressure;
        for (int i = 0; i * frame < ms; ++i) Frame();
    }
};

void PullsAtEveryRate() {
    for (const int frame : {8, 11, 14, 33}) for (const float start : {-.05f, .1f, .3f}) for (const float side : {-.12f, .06f}) {
        Hands h;
        h.frame = frame;
        h.along = start;
        h.across = side;
        h.Hold(0, 200);
        h.Hold(1, 100);
        h.To(start - .13f, 250);
        Check(!h.pulls && h.ticks == 1, "the bolt is felt at the back, and is not closed yet");
        h.Hold(0, 60);
        Check(h.pulls == 1, "letting go closes it");
        h.Hold(0, 500);
        Check(h.pulls == 1, "once");
    }
    Hands h;
    h.Hold(0, 200);
    h.Hold(1, 100);
    h.To(-.03f, 250);
    h.To(.1f, 250);
    Check(h.pulls == 1, "a hand that follows it forward closes it too");
}

// "It must have a resistance": the farther back, the stronger, up to the click where the bolt stops.
void TheSpringGrowsHeavier() {
    for (const int frame : {8, 11, 14, 33}) {
        Hands h;
        h.frame = frame;
        h.Hold(0, 200);
        h.Hold(1, 100);
        Check(h.felt.empty(), "a hand that only holds the bolt feels nothing");
        h.To(.02f, 400);
        Check(!h.ticks && h.felt.size() >= 4 && h.felt.back() < .5f, "eight centimetres are not enough, and the spring is felt");
        h.To(-.03f, 200);
        Check(h.ticks == 1 && std::ranges::is_sorted(h.felt) && h.felt.front() < .2f && h.felt.back() > .8f, "it ends in a click");
        const auto taps = h.felt.size();
        h.To(-.06f, 200);
        Check(h.felt.size() == taps, "past the stop there is nothing more to feel");
        h.Hold(0, 100);
        Check(h.pulls == 1, "and it closes");
    }
    Hands h;
    h.Hold(0, 200);
    h.Hold(1, 100);
    h.To(.02f, 300);
    h.Hold(0, 100);
    Check(!h.pulls && !h.ticks, "a bolt let go half way does not count");
}

void WhatIsNoPull() {
    {
        Hands h;
        h.Hold(0, 200);
        h.To(-.05f, 250);
        Check(!h.pulls && !h.ticks, "an open hand passing by");
    }
    {
        Hands h;
        h.along = .3f;
        h.Hold(0, 100);
        h.Hold(1, 2000);
        for (int i = 0; i < 20; ++i) h.To(.3f - .004f * float(i), 200);  // 7.6 cm in four seconds
        Check(!h.pulls && !h.ticks, "a hand that slides slowly along the gun it supports");
    }
    {
        Hands h;
        h.Hold(0, 100);
        h.Hold(1, 100);
        for (int i = 0; i < 40; ++i) {  // the whole gun moves half a metre with both hands
            h.gun.position.z += .012f;
            h.Frame();
        }
        Check(!h.pulls && !h.ticks, "both hands moving the gun");
    }
    {
        Hands h;
        h.across = -.45f;
        h.Hold(0, 100);
        h.Hold(1, 100);
        h.To(-.1f, 250);
        h.Hold(0, 100);
        Check(!h.pulls && !h.ticks, "a hand far from the gun");
    }
    {
        Hands h;
        h.Hold(1, 300);
        h.To(-.02f, 250);
        h.Hold(0, 100);
        Check(!h.pulls, "a grip that was closed all along has to open first");
        h.To(.1f, 100);
        h.Hold(1, 100);
        h.To(-.02f, 250);
        h.Hold(0, 100);
        Check(h.pulls == 1, "and then it counts");
    }
    {
        Hands h;
        h.Hold(0, 100);
        h.Hold(1, 100);
        h.along = -.1f;  // 20 cm in one frame
        h.Frame();
        h.Hold(1, 100);
        h.Hold(0, 100);
        Check(!h.pulls && !h.ticks, "a jump of the tracking");
    }
}

void LostHandAndHalfClosedGrip() {
    Hands h;
    h.Hold(0, 100);
    h.Hold(1, 100);
    h.To(-.03f, 200);
    Check(h.ticks == 1, "the bolt is back");
    h.seen = false;
    h.Hold(1, 300);
    h.seen = true;
    h.Hold(1, 100);
    h.Hold(0, 100);
    Check(!h.pulls, "a hand lost for long in the middle closes nothing");
    h.To(.1f, 100);
    h.Hold(.5f, 200);
    h.To(-.03f, 200);
    Check(!h.pulls && h.ticks == 1, "a half closed grip holds nothing");
    h.To(.1f, 100);
    h.Hold(0, 100);
    h.Hold(1, 100);
    h.To(-.03f, 200);
    h.bound = false;
    h.Hold(0, 100);
    Check(!h.pulls, "a binding that went missing is no opening");
    h.bound = true;
    h.To(.1f, 100);
    h.Hold(0, 100);
    h.Hold(1, 100);
    h.grip = .5f;  // relaxed on the way back, and still a grip
    h.To(-.03f, 200);
    h.Hold(0, 60);
    Check(h.pulls == 1, "after all that a clean pull still works");
}

// The headset loses the left hand behind the gun for a moment. Where it comes back tells whether it went on pulling.
void ALossOnTheWay() {
    for (const int frame : {8, 11, 14, 33}) for (const int loss : {50, 100, 170}) for (const float at : {.03f, .09f}) {
        Hands h;
        h.frame = frame;
        h.along = .3f;
        h.Hold(0, 200);
        h.Hold(1, 100);
        h.To(.3f - at, 150);
        h.seen = false;
        h.To(.3f - at - .04f, loss);
        h.seen = true;
        h.To(.17f, 60);
        if (h.ticks != 1) std::fprintf(stderr, "%d ms frames, %d ms lost %.0f cm into the pull: %d ticks\n", frame, loss, at * 100, h.ticks);
        Check(h.ticks == 1 && !h.pulls, "a hand that comes back farther along has gone on pulling");
        h.Hold(0, 60);
        Check(h.pulls == 1, "and letting go closes the bolt");
    }
    struct Case { const char* why; int loss; float back; bool opens; };
    for (const auto& c : {Case{"a hand that comes back ahead of where it was lost", 100, .02f, false},
                          Case{"a hand lost for longer than a moment", 260, -.05f, false},
                          Case{"a hand that comes back far beside the gun", 100, -.03f, true}}) {
        Hands h;
        h.along = .3f;
        h.Hold(0, 200);
        h.Hold(1, 100);
        h.To(.26f, 150);
        h.seen = false;
        h.Hold(1, c.loss);
        h.seen = true;
        h.along = .26f + c.back;
        if (c.opens) h.across = -.4f;
        h.Frame();
        h.To(h.along - .10f, 100);  // a whole pull from where it began, and not from where the hand came back
        h.Hold(0, 100);
        Check(!h.pulls && !h.ticks, c.why);
    }
}

void AHurriedHandClosesEarly() {
    Hands h;
    h.along = .7f;
    h.Hold(0, 100);
    h.grip = 1;
    h.To(.12f, 200);
    h.To(.02f, 200);
    h.Hold(0, 60);
    Check(h.pulls == 1, "a hand that closed just before it arrived still has the bolt");
    Hands late;
    late.along = .7f;
    late.Hold(0, 100);
    late.Hold(1, 900);
    late.To(.12f, 200);
    late.To(.02f, 200);
    late.Hold(0, 60);
    Check(!late.pulls, "one that closed long before does not");
}

}  // namespace

int main() {
    PullsAtEveryRate();
    TheSpringGrowsHeavier();
    WhatIsNoPull();
    LostHandAndHalfClosedGrip();
    ALossOnTheWay();
    AHurriedHandClosesEarly();
}
