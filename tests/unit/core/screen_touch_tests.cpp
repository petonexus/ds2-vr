// A finger on the watch beside the flat screen presses View, once per touch, and one that came from the world presses nothing (#137).
#include "core/screen_touch.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "screen touch: %s\n", why);
    std::exit(1);
}

struct Player {
    unsigned ms = 11;
    std::uint64_t now = 1000;
    core::Pose head{{}, {0, 1.6f, 0}};
    core::SignHands hands;
    core::Vec3 watch;
    core::ScreenTouch touch;
    bool up = true, quiet = true, held = false;
    int presses = 0, ticks = 0, other = 0;
    unsigned longest = 0, down = 0;

    // The left forearm lies across the chest with the back of the hand to the eyes, and the head looks at it.
    Player() {
        const auto to_eyes = core::Vec3{0, .35f, .30f} * (1 / core::Length({0, .35f, .30f}));
        const core::Vec3 x = to_eyes * -1, y{-1, 0, 0};
        hands[0] = {core::Pose{core::FromAxes(x, y, core::Cross(x, y)), {.03f, 1.25f, -.30f}}, {0, 0, 0}, true, false};
        const float pitch = -std::atan2(.35f, .30f);
        head.orientation = {std::sin(pitch / 2), 0, 0, std::cos(pitch / 2)};
        watch = core::WristPanel(*hands[0].grip).position;
        hands[1].curl = {0, 1, 1};
        Finger(.3f);
    }
    void Finger(float gap) { hands[1].grip = core::Pose{{}, watch + core::Vec3{gap, .10f, .03f}}; }
    void For(unsigned total) {
        for (unsigned t = 0; t < total; t += ms) {
            now += ms;
            const auto buttons = touch.Follow(now, head, hands, up, quiet);
            const bool view = buttons & core::kPadBack;
            other |= buttons & ~core::kPadBack;
            presses += view && !held;
            down = view ? down + ms : 0;
            longest = std::max(longest, down);
            held = view;
            ticks += touch.TakeTick().Any();
        }
    }
};

}  // namespace

int main() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        Player p;
        p.ms = ms;
        p.For(500);
        p.Finger(.02f);
        p.For(3000);
        Check(p.presses == 1 && p.ticks == 1, "a finger that stays presses once, with one tick");
        Check(p.longest >= core::ScreenTouch::kViewMs - ms && p.longest <= core::ScreenTouch::kViewMs + ms, "for as long as the constant says");
        p.Finger(.3f);
        p.For(300);
        p.Finger(.02f);
        p.For(600);
        Check(p.presses == 2 && p.ticks == 2, "and the next touch presses again");
        Check(!p.other, "never another button, and never Start");

        // He opened the menu with a touch in the world, and the finger is still there as the flat screen comes up.
        Player world;
        world.ms = ms;
        world.up = false;
        world.For(500);
        world.Finger(.02f);
        world.For(400);
        world.up = true;
        world.For(1500);
        Check(!world.presses && !world.ticks, "a touch carried over from the world is none here");
        world.Finger(.3f);
        world.For(300);
        world.Finger(.02f);
        world.For(600);
        Check(world.presses == 1, "once the finger has left the watch it may");

        Player busy;
        busy.ms = ms;
        busy.quiet = false;
        busy.For(500);
        busy.Finger(.02f);
        busy.For(600);
        Check(!busy.presses, "hands that do something else press nothing");
        busy.quiet = true;
        busy.For(600);
        Check(!busy.presses, "nor as they stop, with the finger still there");

        Player gone;
        gone.ms = ms;
        gone.For(500);
        gone.Finger(.02f);
        while (!gone.presses) gone.For(ms);
        gone.up = false;
        gone.longest = 0;
        gone.For(ms);
        Check(!gone.held, "the press ends with the flat screen, so it never goes on in the world");
    }
    std::puts("screen touch: ok");
}
