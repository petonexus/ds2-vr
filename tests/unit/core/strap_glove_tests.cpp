// Gloves stay on the straps while the hands hold them. Positions in centimetres.
#include "core/strap_glove.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "strap glove: %s\n", why);
    std::exit(1);
}

struct Place { float out, up, ahead; };
using Pair = std::array<Place, 2>;  // left, right

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_strap_glove.inl"
constexpr auto& kHolds = kHis;
#else
constexpr Pair kHolds[]{Pair{{{12, -22, 0}, {12, -22, 0}}}, Pair{{{15, -25, 5}, {15, -25, 5}}}};
constexpr Place kFights[]{{12, -25, 30}, {18, -52, 0}, {10, 0, 4}};
constexpr Pair kAway[]{Pair{{{40, -42, 30}, {40, -42, 30}}}};
constexpr Place kOne{12, -22, 0}, kPulled{35, -40, 20};
#endif
constexpr core::HandCurl kOpen{0, 0, 0}, kGrip{0, 1, 0}, kFist{1, 1, 1};

struct Player {
    core::StrapGloves gloves;
    core::Pose head{{}, {0, 1.6f, 0}};
    core::SignHands hands;
    std::array<bool, 2> straps{};
    bool allowed = true, taken = false, falls = false;
    unsigned ms = 11;
    std::uint64_t now = 1000;

    Player() {
        for (std::size_t side = 0; side < 2; ++side) Put(side, {20, -70, 0}), hands[side].curl = kOpen, hands[side].free = true;
        Run(50);
    }
    void Put(std::size_t side, Place at) {
        hands[side].grip = core::Pose{{}, head.position + core::Vec3{(side ? at.out : -at.out) / 100, at.up / 100, -at.ahead / 100}};
    }
    void Close(core::HandCurl curl) { for (auto& hand : hands) hand.curl = curl; }
    unsigned Run(unsigned total) {
        for (unsigned t = 0; t < total; t += ms) {
            now += ms;
            gloves.Follow(now, head, core::FloorAxesOf(head), hands, straps, allowed, taken, falls);
        }
        return gloves.holding();
    }
    // Both hands to these places, closed there, and the game takes the straps two frames later.
    unsigned Take(const Pair& at, core::HandCurl curl = kGrip) {
        for (std::size_t side = 0; side < 2; ++side) Put(side, at[side]);
        Run(100);
        Close(curl);
        Run(ms * 2);
        straps = {true, true};
        return Run(100);
    }
};

void HisHolds() {
    for (const unsigned ms : {8u, 11u, 33u}) for (const auto& at : kHolds) {
        Player p;
        p.ms = ms;
        Check(p.Take(at) == 3, "both gloves are on the straps of his own holds");
        for (const Pair& far : kAway) {
            for (std::size_t side = 0; side < 2; ++side) p.Put(side, far[side]);
            Check(p.Run(4000) == 3, "wherever the hands go then");
        }
        p.hands[0].curl = kOpen;
        Check(p.Run(ms) == 2, "a hand that opens lets go at once, and the other one stays");
        p.hands[0].curl = kGrip;
        Check(p.Run(500) == 2, "a hand that closes away from the strap does not have it again");
        p.Close(kOpen);
        Check(!p.Run(ms), "and with both open there is none");
    }
}

void HisFights() {
    for (const unsigned ms : {8u, 11u, 33u}) for (const auto& at : kFights) for (const auto curl : {kGrip, kFist}) {
        Player p;
        p.ms = ms;
        Check(!p.Take({at, at}, curl), "a fist that closed before the body stays in his hand");
    }
    // Fists that closed at the chest strike from there. The game may go on saying that they hold the straps.
    Player p;
    Check(p.Take(kHolds[1], kFist) == 3, "a finger on the trigger holds a strap too");
    p.Put(1, {12, -22, 45});
    Check(p.Run(p.ms) == 1, "until that fist goes out to strike");
    p.Put(1, {8, -26, 2});
    Check(p.Run(500) == 1, "and it does not come back closed");
    Player falls;
    falls.falls = true;
    falls.Take(kHolds[1], kFist);
    falls.Put(1, {12, -22, 45});
    Check(falls.Run(500) == 3, "somebody who falls holds on with whole fists, as far as he leans");
}

void OneHand() {
    // The game takes a single strap with a pull.
    Player p;
    p.Put(0, kOne);
    p.Run(100);
    p.hands[0].curl = kGrip;
    Check(p.Run(p.ms) == 1, "one hand is on its strap at once");
    p.Put(0, kPulled);
    p.straps[0] = true;
    p.hands[0].free = false;
    Check(p.Run(2000) == 1, "and through its pull");
    p.straps[0] = false;
    Check(p.Run(150) == 1, "a frame or two without a word of the game are no end");
    Check(!p.Run(200), "but a hand that the game has elsewhere is not on the strap");
    p.hands[0].free = true;
    Check(!p.Run(500), "until it opens");
}

void AtTheChest() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        Player p;
        p.ms = ms;
        for (std::size_t side = 0; side < 2; ++side) p.Put(side, {16, -39, 3});
        p.Close(kGrip);
        Check(p.Run(ms) == 3, "the lower chest is in reach with a relaxed index finger");
        Player low;
        for (std::size_t side = 0; side < 2; ++side) low.Put(side, {16, -39, 3});
        low.Close(kFist);
        Check(!low.Run(100), "a running fist there is not a grip");
    }
}

void WhatEndsIt() {
    Player off;
    off.Take(kHolds[0]);
    off.taken = true;
    Check(!off.Run(off.ms), "the backpack comes off, and the hands are free of the straps");
    off.taken = false;
    Check(!off.Run(500), "until they open");
    Player none;
    none.allowed = false;
    Check(!none.Take(kHolds[0]), "with a gun, a crate or no backpack there is no strap");
    none.allowed = true;
    Check(!none.Run(300), "and hands that were closed all the time take none afterwards");
    Player lost;
    lost.Take(kHolds[0]);
    const auto grip = lost.hands[0].grip;
    lost.hands[0].grip.reset();
    lost.Run(300);
    lost.hands[0].grip = grip;
    Check(lost.Run(lost.ms) == 3, "a controller out of sight for a moment still has its strap");
}

}  // namespace

int main() {
    AtTheChest();
    HisHolds();
    HisFights();
    OneHand();
    WhatEndsIt();
    std::puts("strap glove: ok");
}
