// Collect what is offered with a low open hand, walking or reaching out from rest.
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
    Check(!presses(.45f, -.65f, kOpen, false, true, true), "nor a hand already out at rest");
    Check(!presses(.45f, -.65f, kOpen, true, false, true), "nor one that holds or could take something");
    Check(!presses(.45f, -.65f, kOpen, true, true, false), "nor where the body says no");
}

void Reach(Walker& p, std::size_t side) {
    p.Put(side, .22f, -.65f, .1f);
    p.For(100);
    for (int i = 1; i <= 10; ++i) {
        p.Put(side, .22f + .023f * static_cast<float>(i), -.65f, .1f);
        p.For(p.ms);
    }
}

void FromRest() {
    for (const unsigned ms : {8u, 11u, 33u}) for (const std::size_t side : {std::size_t{0}, std::size_t{1}}) {
        Walker p(ms);
        p.walks = false;
        Reach(p, side);
        p.For(150);
        Check(!p.presses, "a short sweep from rest is not a collection");
        p.For(1500);
        Check(p.presses == 1 && p.ticks[side] == 1, "one reach from rest collects once, with feedback on the reaching hand");
        Reach(p, side);
        p.For(400);
        Check(p.presses == 2, "bring the hand in and reach again for the next crystal");

        Walker down(ms);
        down.walks = false;
        down.Put(side, .43f, -.40f, .1f);
        down.For(100);
        for (int i = 1; i <= 10; ++i) {
            down.Put(side, .43f, -.40f - .025f * static_cast<float>(i), .1f);
            down.For(ms);
        }
        down.For(700);
        Check(down.presses == 1 && down.ticks[side] == 1, "lowering a hand already out to the side is also a reach");

        Walker q(ms);
        q.walks = false;
        q.offered = false;
        Reach(q, side);
        q.For(500);
        q.offered = true;
        q.For(1000);
        Check(!q.presses, "a new offer under a parked hand cannot start a reach");
        Reach(q, side);
        q.For(100);
        q.hands[side].grip.reset();
        q.For(150);
        q.Put(side, .45f, -.65f, .1f);
        q.For(600);
        Check(!q.presses, "tracking recovery is not a reach");
    }
}

void ShortReach() {
    for (const unsigned ms : {7u, 11u, 22u, 33u}) for (std::size_t side = 0; side < 2; ++side) {
        const auto move = [&](Walker& p, float ahead, bool both = false) {
            for (int i = 0; i <= 10; ++i) {
                const float out = .22f + .01f * static_cast<float>(i);
                p.Put(side, out, -.62f, ahead);
                if (both) p.Put(1 - side, out, -.62f, ahead);
                p.For(ms);
            }
        };
        Walker p(ms);
        p.walks = false;
        move(p, .10f);
        p.For(200);
        Check(!p.presses, "a short reach still needs a pause");
        p.For(1500);
        Check(p.presses == 1 && p.ticks[side] == 1, "a deliberate reach to 32 cm at rest collects once");
        move(p, .10f);
        p.For(500);
        Check(p.presses == 2, "return and reach again");

        Walker q(ms);
        move(q, .10f);
        q.For(800);
        Check(!q.presses, "the walking gesture still needs the wider margin");
        q.walks = false;
        q.For(800);
        Check(!q.presses, "stopping with a hand parked does not collect");
        move(q, -.06f);
        q.For(800);
        Check(!q.presses, "a short reach behind the hip does not collect");
        move(q, .10f, true);
        q.For(800);
        Check(!q.presses, "spreading both hands a short way collects nothing");

        Walker jump(ms);
        jump.walks = false;
        jump.For(100);
        jump.Put(side, .32f, -.62f, .10f);
        jump.For(600);
        Check(!jump.presses, "a jump to the nearer pose is not a reach");

        Walker passing(ms);
        passing.walks = false;
        move(passing, .10f);
        for (unsigned t = 0; t < 700; t += ms) {
            passing.Put(side, .32f, -.62f, .10f + .0003f * static_cast<float>(t));
            passing.For(ms);
        }
        Check(!passing.presses, "a hand sweeping steadily forward never paused for a crystal");

        Walker hip(ms);
        hip.walks = false;
        move(hip, -.06f);
        hip.head.position.z += .12f;
        hip.For(500);
        Check(!hip.presses, "leaning back cannot turn a stroke behind the hip into a pickup");
    }
}

void OfferEnds() {
    for (const bool walks : {true, false}) {
        Walker p(10);
        p.walks = walks;
        Reach(p, 0);
        p.For(300);
        Check(p.held, "a tap has started");
        p.offered = false;
        p.For(10);
        Check(!p.held, "the same button may mean something else as soon as the offer ends");
        p.offered = true;
        p.For(150);
        Check(!p.held && p.presses == 1, "a flickering offer cannot resume or repeat the interrupted tap");
    }
}

void Balance() {
    for (const bool walks : {true, false}) {
        Walker p(11);
        p.walks = walks;
        for (float out : {.22f, .34f, .42f, .49f}) {
            p.Put(0, out, -.56f, .04f);
            p.Put(1, out, -.56f, .04f);
            p.For(80);
        }
        p.For(900);
        Check(!p.presses, "two spread arms steady the load and collect nothing");
    }
    Walker lean(11);
    lean.walks = false;
    lean.Put(1, .22f, -.65f, .1f);
    lean.For(100);
    for (int step = 1; step <= 10; ++step) {
        lean.head.position.x = -.023f * static_cast<float>(step);
        lean.For(11);
    }
    lean.For(700);
    Check(!lean.presses, "leaning away from a stationary controller is not reaching out");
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
    FromRest();
    ShortReach();
    OfferEnds();
    Balance();
    Swings();
    Gaps();
    std::puts("low hand: ok");
}
