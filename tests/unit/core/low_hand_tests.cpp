// An open hand held low and out while he walks collects what the game offers, and nothing else.
#include "core/low_hand.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "low hand: %s\n", why);
    std::exit(1);
}

constexpr core::HandCurl kOpen{0, 0, 0}, kFist{0, 1, 1};

struct Walker {
    unsigned ms = 11;
    std::uint64_t now = 1000;
    core::Pose head{{}, {0, 1.6f, 0}};
    core::SignHands hands;
    core::LowHand low;
    bool walks = true, offered = true, allowed = true, held = false;
    int presses = 0, ticks[2]{};
    std::uint64_t down = 0, longest = 0;

    explicit Walker(unsigned step) : ms(step) {
        for (std::size_t side = 0; side < 2; ++side) Put(side, .2f, -.7f, 0), hands[side].curl = kOpen, hands[side].free = true;
    }
    void Put(std::size_t side, float out, float up, float ahead) {
        hands[side].grip = core::Pose{{}, head.position + core::Vec3{side ? out : -out, up, -ahead}};
    }
    void For(unsigned total) {
        for (unsigned t = 0; t < total; t += ms) {
            now += ms;
            const bool button = low.Follow(now, head, core::FloorAxesOf(head), hands, walks, offered, allowed);
            const auto took = low.took();
            Check(took.has_value() == (button && !held), "a press begins with one hand, which feels it");
            if (took) ++ticks[*took];
            presses += button && !held;
            down = button ? down + ms : 0;
            longest = std::max(longest, down);
            held = button;
        }
    }
};

// The numbers of issue 150: 40 cm out, 55 cm under the eyes, for 0.3 s.
void Collects() {
    for (const unsigned ms : {8u, 11u, 33u}) for (const std::size_t side : {std::size_t{0}, std::size_t{1}}) {
        Walker p(ms);
        p.For(2000);
        Check(!p.presses, "arms that hang beside the body collect nothing");
        p.Put(side, .45f, -.65f, .1f);
        p.For(250);
        Check(!p.presses, "nor does a hand that is out there for a moment");
        p.For(400);
        Check(p.presses == 1 && p.ticks[side] == 1 && !p.ticks[1 - side], "one that stays collects, and that hand alone feels it");
        Check(p.longest >= 100 && p.longest <= 160, "with one short press");
        p.For(1000);
        Check(p.presses >= 2 && p.presses <= 4, "and goes on where there is more, twice a second at most");
        const int before = p.presses;
        p.offered = false;
        p.For(3000);
        Check(p.presses == before, "without the game's offer it presses nothing");
        p.offered = true;
        p.For(100);
        Check(p.presses == before + 1, "and takes the next one as it comes up");
    }
}

void OnlyThere() {
    const auto presses = [](float out, float up, core::HandCurl curl, bool walks, bool free, bool allowed) {
        Walker p(11);
        p.walks = walks, p.allowed = allowed;
        p.hands[1].free = free;
        p.hands[1].curl = curl;
        p.Put(1, out, up, .1f);
        p.For(2000);
        return p.presses;
    };
    Check(presses(.41f, -.56f, kOpen, true, true, true) > 0, "just far enough out and low enough");
    Check(!presses(.39f, -.65f, kOpen, true, true, true), "not a hand nearer than 40 cm");
    Check(!presses(.45f, -.54f, kOpen, true, true, true), "nor one that is not low");
    Check(!presses(.45f, -.65f, kFist, true, true, true), "nor a closed one");
    Check(!presses(.45f, -.65f, {1, 0, 0}, true, true, true), "nor one with the trigger pulled");
    Check(!presses(.45f, -.65f, kOpen, false, true, true), "nor while he stands");
    Check(!presses(.45f, -.65f, kOpen, true, false, true), "nor one that holds or could take something");
    Check(!presses(.45f, -.65f, kOpen, true, true, false), "nor where the body says no");
}

// Arms that swing: out to 45 cm at the end of each way, which lasts a fifth of a second there.
void Swings() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        Walker p(ms);
        for (unsigned t = 0; t < 20000; t += ms) {
            const float swing = std::sin(static_cast<float>(t) * .00628f);  // one way and back in a second
            p.Put(0, .25f + .20f * std::max(0.f, swing), -.7f, .2f * swing);
            p.Put(1, .25f + .20f * std::max(0.f, -swing), -.7f, -.2f * swing);
            p.For(ms);
        }
        Check(!p.presses, "arms that swing in a walk collect nothing");
    }
}

// A frame or two without the hand is no new beginning, and a longer gap is.
void Gaps() {
    for (const bool shortly : {true, false}) {
        Walker p(10);
        p.Put(1, .45f, -.65f, .1f);
        p.For(200);
        p.hands[1].grip.reset();
        p.For(shortly ? 40 : 100);
        p.Put(1, .45f, -.65f, .1f);
        p.For(150);
        Check(p.presses == (shortly ? 1 : 0), "a hand that the headset misses for a moment is still there");
    }
}

}  // namespace

int main() {
    Collects();
    OnlyThere();
    Swings();
    Gaps();
    std::puts("low hand: ok");
}
