// Issue 141: a box tossed up comes down into the hand that closes on it, and no other box goes into any hand.
#include "core/air_catch.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
using core::AirCatch;
using core::Vec3;

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "air catch: %s\n", why.c_str());
    std::exit(1);
}

constexpr float kGravity = 9.81f;
constexpr Vec3 kLeft{-.2f, .3f, 1.2f}, kRight{.2f, .3f, 1.2f};

// One flight as the game's frames see it, with Windows' clock in steps of a sixty-fourth of a second.
struct Flight {
    Vec3 from, velocity, place;
    int fps;
    AirCatch rule;
    float seconds = 0;
    bool lies = false;
    static std::uint64_t Tick(double after) { return static_cast<std::uint64_t>(std::floor((100 + after) * 64) * 15.625); }
    std::uint64_t now() const { return Tick(seconds); }
    Flight(Vec3 start, Vec3 way, int frames) : from(start), velocity(way), place(start), fps(frames) { rule.LetGo(now()); }
    void Step() {
        seconds += 1.f / static_cast<float>(fps);
        if (!lies) place = from + velocity * seconds - Vec3{0, 0, .5f * kGravity * seconds * seconds};
        if (place.z <= .15f) place.z = .15f, lies = true;
        rule.See(now(), place, {kLeft, kRight});
    }
    // To the middle, less the smallest half of a box.
    float Gap(Vec3 palm) const { return std::max(0.f, core::Length(place - palm) - .15f); }
    std::string About(const char* what) const { return std::string(what) + ", " + std::to_string(fps) + " frames a second, after " + std::to_string(seconds) + " s"; }
};

constexpr int kRates[]{30, 45, 60, 72, 90, 120};

void UpAndDown() {
    for (const int fps : kRates) {
        for (const float speed : {2.f, 3.f, 4.f}) {
            Flight f(kRight, {0, 0, speed}, fps);
            const float top = speed / kGravity;
            while (f.seconds + 1.f / static_cast<float>(fps) < top) {
                f.Step();
                Check(!f.rule.Meets(1, f.Gap(kRight)), f.About("the hand that tossed it does not take it back on the way up"));
                if (f.seconds > .12f && core::Length(f.place - kRight) < AirCatch::kAround)
                    Check(f.rule.Around(1, f.now()), f.About("but it may be about to close on it, also at the top"));
            }
            while (f.seconds < 2 * top - .5f / static_cast<float>(fps)) f.Step();
            Check(f.rule.comes(1) && f.rule.Meets(1, f.Gap(kRight)), f.About("on the way down it is caught"));
            Check(!f.rule.Meets(1, AirCatch::kReach + .01f), "within the reach of the hand and no further");
        }
    }
}

void HandToHand() {
    for (const int fps : kRates) {
        Flight f(kLeft, {2, 0, 1}, fps);
        while (f.seconds < .2f) f.Step();
        Check(f.rule.Meets(1, f.Gap(kRight)), f.About("the other hand catches what comes to it"));
        Check(!f.rule.comes(0), f.About("and the one that threw it does not"));
    }
}

void ThrownAway() {
    for (const int fps : kRates) {
        Flight f(kRight, {0, 4, 2}, fps);
        while (f.seconds < 1.5f) {
            f.Step();
            Check(!f.rule.Meets(1, 0) && !f.rule.Meets(0, 0), f.About("a throw is no catch, however near the hand closes"));
            if (f.seconds > .4f) Check(!f.rule.Around(1, f.now()) && !f.rule.Around(0, f.now()), f.About("and keeps no hand once it is away"));
        }
        Check(!f.rule.Flies(f.now()), f.About("where it lies it does not fly"));
    }
}

void AtRest() {
    Flight f({.2f, .3f, .15f}, {}, 72);
    for (int i = 0; i < 72; ++i) {
        f.Step();
        Check(!f.rule.Meets(1, 0) && !f.rule.Around(1, f.now()), "a box that lies there is left to the ordinary pick-up");
    }
}

void OnlyForAWhile() {
    AirCatch rule;
    Check(!rule.Open(1000), "before anything was let go there is nothing to catch");
    rule.LetGo(1000);
    Check(rule.Open(1000 + AirCatch::kWindowMs) && !rule.Open(1001 + AirCatch::kWindowMs) && !rule.Open(999), "two seconds, and no longer");
    rule.Forget();
    Check(!rule.Open(1000), "nor after somebody has it");
}

void TheStrengthOfAToss() {
    const auto same = [](Vec3 a, Vec3 b) { return core::Length(a - b) < 1e-5f; };
    Check(same(core::TossFlight({0, 0, 4}), {0, 0, 4}) && same(core::TossFlight({1, 1, 4}), {1, 1, 4}), "a steep toss keeps the hand's own speed");
    for (const Vec3 way : {Vec3{0, 4, 0}, Vec3{0, 4, 3}, Vec3{0, 3, 4}, Vec3{0, 0, -4}})
        Check(same(core::TossFlight(way), core::CargoFlight::Of(way)), "any other throw has the strength it had");
}

}  // namespace

int main() {
    UpAndDown();
    HandToHand();
    ThrownAway();
    AtRest();
    OnlyForAWhile();
    TheStrengthOfAToss();
}
