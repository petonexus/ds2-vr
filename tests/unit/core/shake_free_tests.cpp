// Hands that shake press the button that the game asks for while something holds the player, and only then.
#include "core/shake_free.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_shake.h"
#endif

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "shake free: %s\n", why);
    std::exit(1);
}

struct Presses {
    int count = 0;
    std::uint64_t first = 0, last = 0, shortest = 10000, down_at = 0, up_at = 0, least_pause = 10000;
    bool down = false;
    void Add(std::uint64_t now, bool held) {
        if (held && !down) {
            if (!count++) first = now;
            else least_pause = std::min(least_pause, now - up_at);
            down_at = now;
        } else if (!held && down) shortest = std::min(shortest, now - down_at), up_at = now;
        if (held) last = now;
        down = held;
    }
};

#ifdef DS2VR_WITH_REPLAYS
core::Vec3 At(const std::array<int, 3>& cm) { return core::Vec3{static_cast<float>(cm[0]), static_cast<float>(cm[1]), static_cast<float>(cm[2])} * .01f; }

// His own hands at the pace of a frame, and then still for two seconds.
Presses His(unsigned ms, bool held, bool left = true, bool right = true, float size = 1) {
    core::ShakeFree shake;
    Presses presses;
    std::size_t next = 1;
    for (unsigned t = kHisShake[0].ms; t < 5800; t += ms) {
        while (next + 1 < std::size(kHisShake) && kHisShake[next].ms < static_cast<int>(t)) ++next;
        const auto &a = kHisShake[next - 1], &b = kHisShake[next];
        const float part = std::min(1.f, static_cast<float>(static_cast<int>(t) - a.ms) / static_cast<float>(b.ms - a.ms));
        const auto between = [&](const auto& from, const auto& to) { return (At(from) + (At(to) - At(from)) * part) * size; };
        presses.Add(t, shake.Follow(1000 + t, {left ? std::optional(between(a.left, b.left)) : std::nullopt,
                                               right ? std::optional(between(a.right, b.right)) : std::nullopt}, held, false));
    }
    return presses;
}

void HisShake() {
    for (const unsigned ms : {8u, 11u, 14u, 33u}) {
        const auto both = His(ms, true);
        Check(both.count >= 12 && both.first < 1000, "his shaking presses the button three times a second, from its first way back");
        Check(both.shortest >= 90 && both.least_pause >= 140, "and lets go of it for a moment after each press");
        Check(both.last < 3800 + 900, "until the hands rest");
        Check(His(ms, true, true, false).count >= 3 && His(ms, true, false, true).count >= 10, "one hand is enough");
        Check(!His(ms, false).count, "nothing holds him, and the same hands press nothing");
        Check(!His(ms, true, true, true, .3f).count, "nor do hands that only tremble");
    }
}
#endif

void WhatIsNoShake() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        core::ShakeFree reach, walk, turn;
        Presses reached, walked, turned;
        for (unsigned t = 0; t < 6000; t += ms) {
            const float s = static_cast<float>(t) / 1000;
            // A hand that goes out fast and stays there, arms that hang and sway slowly, and a body that turns round.
            reached.Add(t, reach.Follow(1000 + t, {core::Vec3{0, 0, -std::min(.6f, 2 * s)}, std::nullopt}, true, false));
            walked.Add(t, walk.Follow(1000 + t, {core::Vec3{0, 0, .10f * std::sin(3.5f * s)}, core::Vec3{0, 0, -.10f * std::sin(3.5f * s)}}, true, false));
            turned.Add(t, turn.Follow(1000 + t, {core::Vec3{std::sin(s), 0, std::cos(s)}, core::Vec3{-std::sin(s), 0, -std::cos(s)}}, true, false));
        }
        Check(!reached.count, "one way alone is no shaking");
        Check(!walked.count, "nor are arms that sway beside the body");
        Check(!turned.count, "nor a body that turns");
    }
}

void TheButtonAndTheWord() {
    const auto hand = [](unsigned t) { return std::array<std::optional<core::Vec3>, 2>{core::Vec3{.2f * std::sin(static_cast<float>(t) * .01f), 0, 0}, std::nullopt}; };
    core::ShakeFree shake;
    Presses presses;
    unsigned t = 0;
    for (; t < 1500; t += 11) presses.Add(t, shake.Follow(1000 + t, hand(t), true, false));
    Check(presses.count >= 3, "a hand that shakes");
    for (; t < 1800; t += 11) Check(!shake.Follow(1000 + t, hand(t), true, true), "keeps out of the way of his own press");
    Presses after;
    for (; t < 2800; t += 11) after.Add(t, shake.Follow(1000 + t, hand(t), true, false));
    Check(after.count >= 3 && after.first >= 1800 + 130, "and goes on after it, with the button up in between");
    for (; t < 3400; t += 11) after.Add(t, shake.Follow(1000 + t, hand(t), t % 3 == 0, false));
    Check(after.last > 3100, "a word that is missing for a few frames is no end");
    for (const unsigned end = t + 250; t < end; t += 11) shake.Follow(1000 + t, hand(t), false, false);
    for (const unsigned end = t + 1000; t < end; t += 11) Check(!shake.Follow(1000 + t, hand(t), false, false), "but he is free, and the button with him");
}

}  // namespace

int main() {
#ifdef DS2VR_WITH_REPLAYS
    HisShake();
#endif
    WhatIsNoShake();
    TheButtonAndTheWord();
    std::puts("shake free: ok");
}
