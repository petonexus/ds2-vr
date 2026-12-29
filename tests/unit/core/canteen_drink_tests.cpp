// The left fist that goes to the mouth twice and drinks, and the many hands that do not.
#include "core/canteen_drink.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_drink.h"
#endif

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "canteen drink: %s\n", why);
    std::exit(1);
}

using Lack = core::CanteenWord::Lack;
constexpr core::HandCurl kOpen{0, 0, 0}, kFist{1, 1, 1};

struct Player {
    unsigned ms = 11;
    std::uint64_t now = 1000;
    core::Pose head{{}, {0, 1.6f, 0}};
    core::SignHands hands;
    core::CanteenDrink drink;
    core::CanteenWord game;
    bool free = true, light = true, asked = false;
    int asks = 0, frames = 0, counts = 0, looks = 0, misses = 0, dry = 0;
    std::uint64_t counted = 0, drank = 0;  // when the first of the two came, and the second
    std::string why;                       // of the last miss
    std::optional<core::CanteenWord> read;  // by the game's side after the last question: the next one is answered with it

    explicit Player(unsigned step = 11) : ms(step) {
        game.lack = Lack::None;
        for (std::size_t side = 0; side < 2; ++side) hands[side].curl = kOpen, hands[side].free = true;
        hands[0].grip = core::Pose{{}, {-.27f, .95f, -.02f}};
        hands[1].grip = core::Pose{{}, {.3f, .9f, -.1f}};
    }
    void Frame() {
        now += ms;
        std::optional<core::CanteenWord> word;
        if (drink.listens()) {
            ++looks;
            word = read.value_or(core::CanteenWord{});
            read = game;
        }
        const bool ask = drink.Follow(now, head, hands, word, free && light, light);
        if (ask && !asked) ++asks, drank = now;
        frames += ask;
        if (drink.counts()) ++counts, counted = now;
        dry += drink.dry();
        if (drink.missed()) ++misses, why = drink.missed()->Text();
        asked = ask;
    }
    void For(unsigned total) { for (unsigned t = 0; t < total; t += ms) Frame(); }
    void Move(core::Vec3 to, unsigned total, std::size_t side = 0) {
        const auto from = hands[side].grip->position;
        for (unsigned t = ms; t <= total + ms; t += ms) {
            hands[side].grip->position = from + (to - from) * (t >= total ? 1.f : static_cast<float>(t) / static_cast<float>(total));
            Frame();
        }
    }
    // As he had it there: at the lips, 17 cm before them, and 45 ahead and 20 lower between the two.
    core::Vec3 Mouth(std::size_t side = 0) const { return head.position + core::Rotate(head.orientation, {side ? -.02f : .02f, -.08f, -.18f}); }
    core::Vec3 Out() const { return head.position + core::Vec3{-.08f, -.24f, -.53f}; }
    void Close(std::size_t side = 0) { hands[side].curl = kFist, For(60); }
    void Open(std::size_t side = 0) { hands[side].curl = kOpen, For(60); }
    void Twice(std::size_t side = 0) {
        Move(Mouth(side), 500, side);
        For(200);
        Move(Out(), 350, side);
        Move(Mouth(side), 350, side);
        For(300);
    }
};

#ifdef DS2VR_WITH_REPLAYS
// His own two ways to the mouth, turned any way and with any step between the frames.
void His() {
    const auto play = [](Player& p, float turned, unsigned slow_at = 0, unsigned slow = 0) {
        const core::Quat way{0, std::sin(turned / 2), 0, std::cos(turned / 2)};
        const auto put = [&](unsigned at) {
            std::size_t i = 1;
            while (i + 1 < kRecordedDrink.size() && kRecordedDrink[i].ms < at) ++i;
            const auto &a = kRecordedDrink[i - 1], &b = kRecordedDrink[i];
            const float part = std::clamp(static_cast<float>(at - a.ms) / static_cast<float>(b.ms - a.ms), 0.f, 1.f);
            const auto between = [&](float x, float y) { return x + (y - x) * part; };
            const float up = between(a.up, b.up) * .00872665f;
            p.head = {core::Multiply(way, {std::sin(up), 0, 0, std::cos(up)}), {3, between(a.eyes, b.eyes), -2}};
            const auto hand = [&](const auto& from, const auto& to) {
                return p.head.position + core::Rotate(way, core::Vec3{between(from[0], to[0]), between(from[1], to[1]), between(from[2], to[2])} * .01f);
            };
            p.hands[0].grip->position = hand(a.left, b.left);
            p.hands[1].grip->position = hand(a.right, b.right);
        };
        p.hands[0].curl = kFist;
        put(0);
        p.For(200);
        const auto began = p.now;
        bool late = false;
        while (p.now - began < kRecordedDrink.back().ms) {
            const auto at = static_cast<unsigned>(p.now - began);
            if (slow && !late && at >= slow_at) p.now += slow - p.ms, late = true;
            put(static_cast<unsigned>(p.now - began) + p.ms);
            p.Frame();
        }
        p.For(500);
        p.counted -= began, p.drank -= began;
    };
    for (const unsigned ms : {8u, 11u, 14u, 33u}) {
        for (const float turned : {0.f, 1.5f, 3.f}) {
            Player p(ms);
            play(p, turned);
            Check(p.counts == 1 && p.counted > 740 && p.counted < 900, "his first way to the mouth counts");
            Check(p.asks == 1 && p.drank > 1880 && p.drank < 2060, "and at the end of the second he drinks at once");
            Check(p.frames * static_cast<int>(ms) <= 250 && !p.misses, "one drink, and no reason why not");
            Check(p.drink.drinks(), "the hand has it until it opens");
            p.Open();
            Check(!p.drink.drinks(), "then it is free");
        }
    }
    for (const unsigned slow : {120u, 240u}) {  // one slow frame of the game at each part of it
        for (unsigned at = 0; at < 2600; at += 90) {
            Player p;
            play(p, 0, at, slow);
            Check(p.counts == 1 && p.asks == 1, "a slow frame loses neither of the two");
        }
    }
}
#endif

void Drinks() {
    Player p;
    p.For(500);
    Check(!p.looks, "a hand that hangs asks the game nothing");
    p.Close();
    p.Twice();
    Check(p.counts == 1 && p.asks == 1 && !p.misses, "twice to the mouth is one drink");
    p.Move(p.Out(), 300);
    p.For(5000);
    Check(p.asks == 1 && !p.misses, "and no other one follows");
    p.Twice();
    Check(p.asks == 2, "until the hand goes there twice again, still closed");
    const auto looks = p.looks;
    p.For(1000);
    Check(p.looks == looks, "the game is asked only between the two");

    Player back;
    back.head.orientation = {std::sin(.35f), 0, 0, std::cos(.35f)};  // the head goes back to drink
    back.Close();
    back.Twice();
    Check(back.asks == 1, "the mouth is where the head has it");

    Player lost;
    lost.Close();
    lost.Move(lost.Mouth(), 500);
    lost.Move(lost.Out(), 300);
    const auto grip = lost.hands[0].grip;
    lost.hands[0].grip.reset();
    lost.For(150);
    lost.hands[0].grip = grip;
    lost.Move(lost.Mouth(), 300);
    Check(lost.asks == 1, "a hand out of sight for a moment keeps the first");
    Player gone;
    gone.Close();
    gone.Move(gone.Mouth(), 500);
    gone.Move(gone.Out(), 300);
    gone.hands[0].grip.reset();
    gone.For(400);
    gone.hands[0].grip = grip;
    gone.Move(gone.Mouth(), 300);
    Check(!gone.asks, "one that is gone for longer does not");
}

void Quiet() {
    const auto none = [](const char* why, auto play) {
        Player p;
        p.For(200);
        play(p);
        p.For(5000);
        Check(!p.asks, why);
    };
    none("once is not twice", [](Player& p) { p.Close(), p.Move(p.Mouth(), 500), p.For(300), p.Move(p.Out(), 400); });
    none("a hand that stays there came once", [](Player& p) {
        p.Close(), p.Move(p.Mouth(), 500);
        for (int i = 0; i < 6; ++i) p.Move(p.Mouth() + core::Vec3{0, -.05f, -.06f}, 200), p.Move(p.Mouth(), 200);
    });
    none("an open hand wipes the face", [](Player& p) { p.Twice(); });
    none("one that closes at the mouth holds the breath", [](Player& p) {
        for (int i = 0; i < 3; ++i) p.Move(p.Mouth(), 400), p.Close(), p.For(500), p.Open(), p.Move(p.Out(), 300);
    });
    none("also when it goes on closed for the second", [](Player& p) {
        p.Move(p.Mouth(), 400), p.Close(), p.Move(p.Out(), 300), p.Move(p.Mouth(), 300);
    });
    none("a hand that opens between the two begins again", [](Player& p) {
        p.Close(), p.Move(p.Mouth(), 400), p.Move(p.Out(), 200), p.Open(), p.Close(), p.Move(p.Mouth(), 300);
    });
    none("two fists are the guard", [](Player& p) { p.Close(), p.Close(1), p.Twice(); });
    none("also when the other one closes on the way", [](Player& p) {
        p.Close(), p.Move(p.Mouth(), 400), p.Move(p.Out(), 200), p.Close(1), p.Move(p.Mouth(), 300);
    });
    none("a hand with something in it eats or stows", [](Player& p) { p.hands[0].free = false, p.Close(), p.Twice(); });
    none("nor with a gun out, in a fight or on a strap", [](Player& p) { p.free = false, p.Close(), p.Twice(); });
    none("nor when that begins between the two", [](Player& p) {
        p.Close(), p.Move(p.Mouth(), 400), p.free = false, p.Move(p.Out(), 200), p.free = true, p.Move(p.Mouth(), 300);
    });
    none("the right hand gets no canteen", [](Player& p) { p.Close(1), p.Twice(1); });
    none("too slow", [](Player& p) {
        p.Close(), p.Move(p.Mouth(), 500), p.Move(p.Out(), 400), p.For(4000), p.Move(p.Mouth(), 400);
    });
    none("too far", [](Player& p) {
        const auto far = p.head.position + core::Vec3{-.05f, -.30f, -.40f};
        for (int i = 0; i < 2; ++i) p.Close(), p.Move(far, 400), p.Move(p.Out(), 300);
    });
    none("at the ear and at the cheek", [](Player& p) {
        const auto ear = p.head.position + core::Vec3{-.14f, -.04f, .07f}, cheek = p.head.position + core::Vec3{-.13f, -.06f, -.02f};
        p.Close();
        for (const auto at : {ear, cheek, ear, cheek}) p.Move(at, 300), p.Move(p.head.position + core::Vec3{-.45f, -.3f, 0}, 300);
    });
    none("a player who bends down to a still fist twice", [](Player& p) {
        p.Close(), p.Move(p.head.position + core::Vec3{0, -.43f, -.30f}, 400);
        const auto up = p.head;
        for (int i = 0; i < 2; ++i) {
            for (float t = 0; t <= 1; t += .05f) {
                p.head = {{-std::sin(.4f * t), 0, 0, std::cos(.4f * t)}, up.position + core::Vec3{0, -.25f, -.25f} * t};
                p.Frame();
            }
            p.For(200), p.head = up, p.For(200);
        }
    });
    none("nor without water", [](Player& p) { p.game.lack = Lack::Water, p.Close(), p.Twice(); });
    none("nor while he drinks", [](Player& p) { p.game.drinks = true, p.Close(), p.Twice(); });
    Player swings;  // the arm of a run, up to the chest and back
    swings.Close();
    for (int i = 0; i < 12; ++i) swings.Move({-.2f, 1.25f, -.3f}, 300), swings.Move({-.27f, .95f, .1f}, 300);
    Check(!swings.asks && !swings.counts && !swings.misses, "an arm that swings says nothing at all");
    Player strap;
    strap.Close();
    strap.Move(strap.Mouth(), 400);
    Check(strap.drink.drinks(), "a fist at the mouth holds no strap");
    strap.Move({-.15f, 1.3f, 0}, 300);
    strap.For(5000);
    Check(!strap.drink.drinks(), "and may have one again when it did not drink");
}

// Chosen in the wheel of items: no hand holds it, and the first that comes to the mouth drinks. In his session of 23 December 2026 the
// hand with the watch was 29 to 34 cm from the mouth while he used the wheel, and the pointing one 34 to 45.
void FromWheel() {
    for (const std::size_t side : {0, 1}) {
        for (const auto curl : {kOpen, kFist}) {
            Player p;
            p.For(300);
            p.hands[0].grip->position = p.head.position + core::Vec3{-.05f, -.12f, -.38f};
            p.hands[1].grip->position = p.head.position + core::Vec3{.18f, -.22f, -.39f};
            p.For(200);
            p.drink.Give();
            Check(p.drink.given(), "he has it at once");
            p.For(1500);
            Check(!p.asks, "neither hand at the wheel drinks");
            p.hands[side].curl = curl;
            auto& hand = p.hands[side].grip->position;
            const auto from = hand, to = p.head.position + core::Vec3{side ? .05f : -.05f, -.12f, -.19f};
            for (int i = 1; i <= 40; ++i) hand = from + (to - from) * (i / 40.f), p.Frame();
            p.For(400);
            Check(p.asks == 1 && !p.drink.given(), "the hand that comes to the mouth does, once, open or closed");
            p.For(1000);
            hand = from, p.For(200), hand = to, p.For(500);
            Check(p.asks == 1, "and it does not go on by itself");
        }
    }
    Player late;
    late.drink.Give();
    late.For(10100);
    late.Move(late.Mouth(), 400);
    late.For(300);
    Check(!late.asks && !late.drink.given(), "after ten seconds he has forgotten it");
    Player there;
    there.hands[0].grip->position = there.Mouth();
    there.For(100);
    there.drink.Give();
    there.For(500);
    Check(!there.asks, "a hand that is there already did not bring it");
    Player twice;
    twice.drink.Give();
    twice.Close();
    twice.Twice();
    Check(twice.asks == 1 && !twice.misses, "who goes there twice for it drinks once");
    Player gun;  // a gun that he only carries stays out for the one from the wheel
    gun.free = false;
    gun.drink.Give();
    gun.Move(gun.Mouth(), 400);
    Check(gun.asks == 1, "with a gun out too");
    Player busy;
    busy.drink.Give();
    busy.For(100);
    busy.light = false;
    busy.Move(busy.Mouth(), 400);
    Check(!busy.asks && busy.drink.given(), "hands with something else to do bring none");
}

// A hand that came to the mouth twice and drank nothing, or once and no more, leaves one line in the log with the reason.
void Says() {
    const auto why = [](const char* says, auto play) {
        Player p;
        p.For(200);
        play(p);
        p.For(5000);
        const bool right = p.misses == 1 && !p.asks && p.why.find(says) != p.why.npos;
        if (!right) std::fprintf(stderr, "%d lines, '%s' has no '%s'\n", p.misses, p.why.c_str(), says);
        Check(right, "one line, and the right one");
        return p;
    };
    why("the left hand came to the mouth once, 8 cm from it, and drinks nothing: it did not come again within 4 s",
        [](Player& p) { p.Close(), p.Move(p.Mouth(), 500); });
    why("once, 8 cm from it, and then no nearer than 28 cm, and drinks nothing: it did not come again", [](Player& p) {
        p.Close(), p.Move(p.Mouth(), 500), p.Move(p.Out(), 300);
        p.Move(p.head.position + core::Vec3{0, -.12f, -.37f}, 300), p.Move(p.Out(), 300);
    });
    why("twice, 8 cm from it, and drinks nothing: it was open on the way", [](Player& p) { p.Twice(); });
    why("open on the way", [](Player& p) {
        p.Close(), p.Move(p.Mouth(), 400), p.Move(p.Out(), 200), p.Open(), p.Move(p.Mouth(), 300);
    });
    why("the other hand was closed", [](Player& p) { p.Close(), p.Close(1), p.Twice(); });
    why("something else to do", [](Player& p) { p.free = false, p.Close(), p.Twice(); });
    why("the right hand came to the mouth twice, 9 cm from it, and drinks nothing: the canteen comes into the left one",
        [](Player& p) { p.Close(1), p.Twice(1); });
    why("drinks already", [](Player& p) { p.game.drinks = true, p.Close(), p.Twice(); });
    why("none on him", [](Player& p) { p.game.lack = Lack::Canteen, p.Close(), p.Twice(); });
    why("feet", [](Player& p) { p.game.lack = Lack::Feet, p.Close(), p.Twice(); });
    why("has not answered", [](Player& p) { p.game.lack = Lack::Answer, p.Close(), p.Twice(); });
    Check(why("no water", [](Player& p) { p.game.lack = Lack::Water, p.Close(), p.Twice(); }).dry == 1, "and the empty canteen is said once");
    Player passes;  // an open hand before the face, as in his play three times in ten minutes
    for (int i = 0; i < 5; ++i) passes.Move(passes.head.position + core::Vec3{-.08f, -.16f, -.26f}, 300), passes.Move(passes.Out(), 300);
    Check(!passes.misses, "an open hand that only passes the face leaves none");
}

// The game's side: what one evaluation reads, at 90 a second.
void Reads() {
    core::CanteenReads reads;
    unsigned asked = 0, places = 0, waters = 0;
    std::uint64_t now = 1000, at = 0;
    const auto second = [&](unsigned every, bool busy = false) {
        places = waters = 0;
        for (unsigned i = 0; i < 90; ++i) {
            now += 11;
            if (every && i % every == 0) ++asked, at = now;
            if (!reads.Place(now, asked, at, busy)) continue;
            ++places;
            waters += reads.Water(now);
        }
    };
    second(0);
    Check(!places, "nobody asked");
    second(9);
    Check(places == 10 && waters >= 5 && waters <= 10, "one reading for each question");
    second(1);
    Check(places == 90 && waters >= 8 && waters <= 10, "somebody who asks in every frame has the water ten times a second");
    second(0);
    Check(places <= 3, "it ends soon after the last question");
    second(0);
    Check(!places, "and stays so");
    second(0, true);
    Check(places == 90 && waters >= 8 && waters <= 10, "a drink is followed to its end");
    second(30);
    Check(places >= 4 && places <= 7, "somebody who asks seldom gets an answer that is not old");
}

void Words() {
    const auto word = core::ReadCanteenWord(R"({"ok": true, "fresh": true, "carried": true, "walks": true, "drinks": false, "asked": false, "water": 619.742676, "holds": 1000, "asks": 0, "begun": 0, "at": [-0.218, -0.027, 1.109], "left": 0.07})");
    Check(word.lack == Lack::None && !word.drinks && word.gap == .07f, "the game's answer is read");
    Check(core::ReadCanteenWord(R"({"ok": true, "fresh": false})").lack == Lack::Answer, "one that is not there yet says nothing");
    Check(core::ReadCanteenWord(R"({"ok": true, "fresh": true, "carried": true, "walks": true, "drinks": false, "water": 0, "left": 0.1})").lack == Lack::Water, "an empty canteen is none");
    Check(core::ReadCanteenWord(R"({"ok": true, "fresh": true, "carried": true, "walks": false, "drinks": false, "water": 9, "left": 0.1})").lack == Lack::Feet, "nor is one in a vehicle");
    Check(core::ReadCanteenWord(R"({"ok": true, "fresh": true, "carried": false, "walks": true, "water": 0})").lack == Lack::Canteen, "nor is one left behind");
    Check(core::ReadCanteenWord("").lack == Lack::Answer, "nor is silence");
}

}  // namespace

int main() {
#ifdef DS2VR_WITH_REPLAYS
    His();
#endif
    Drinks();
    Quiet();
    FromWheel();
    Says();
    Reads();
    Words();
    std::puts("canteen drink: ok");
}
