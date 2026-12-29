// A hand that reaches out and answers the game's prompts on X, Y and B, one or several.
#include "core/prompt_pick.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <optional>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "prompt pick: %s\n", why);
    std::exit(1);
}

using core::PromptButton;
constexpr core::HandCurl kOpen{0, 0, 0}, kFist{0, 1, 1};
constexpr core::Prompt kTruck{168, 5, PromptButton::X, false, true}, kWater{331, 0x118, PromptButton::Y, false, true};
constexpr core::Prompt kRepair{193, 0x48, PromptButton::B, true, true};

struct Player {
    unsigned ms = 11;
    std::uint64_t now = 1000;
    core::Pose head{{}, {0, 1.6f, 0}};
    core::SignHands hands;
    core::PromptList offered;
    bool allowed = true;
    core::PromptPick pick;
    int all = 0, held = 0, moves = 0;  // the buttons since the last Clear, of the last frame, and how often another was picked

    Player() {
        for (std::size_t side = 0; side < 2; ++side) Put(side, .2f, -.7f, 0), hands[side].curl = kOpen, hands[side].free = true;
    }
    void Offer(std::initializer_list<core::Prompt> prompts) {
        offered = {};
        for (const auto& prompt : prompts) offered.Add(prompt);
    }
    void Put(std::size_t side, float out, float up, float ahead) {
        hands[side].grip = core::Pose{{}, head.position + core::Vec3{side ? out : -out, up, -ahead}};
    }
    // The right hand, stretched out before him.
    void Reach(float up) { Put(1, .15f, up, .5f); }
    void For(unsigned total) {
        for (unsigned t = 0; t < total; t += ms) {
            now += ms;
            held = pick.Follow(now, head, core::FloorAxesOf(head), hands, offered, allowed);
            all |= held;
            moves += pick.moved().has_value();
        }
    }
    // From one height to another at 40 cm a second, open.
    void Slide(float from, float to) {
        const int steps = static_cast<int>(std::abs(to - from) / (.4f * static_cast<float>(ms) / 1000)) + 1;
        for (int i = 1; i <= steps; ++i) Reach(from + (to - from) * static_cast<float>(i) / static_cast<float>(steps)), For(ms);
    }
    int Close(unsigned total = 400) {
        all = 0;
        hands[1].curl = kFist;
        For(total);
        return all;
    }
    void Open() { hands[1].curl = kOpen, For(300); }
};

void One() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        Player p;
        p.ms = ms;
        p.Reach(-.3f);
        p.For(300);
        Check(!p.Close(), "nothing offered, nothing pressed");
        p.Open();
        p.Offer({kWater});
        p.For(300);
        Check(!p.pick.shown(), "one prompt needs no list");
        Check(p.Close() == core::kPadY && !p.held, "one prompt is answered by its own button, for a moment");
        p.Open();
        p.Offer({kRepair});
        p.For(300);
        Check(p.Close(1500) == core::kPadB && p.held == core::kPadB, "one that the game wants held is held");
        p.hands[1].curl = kOpen;
        p.For(100);
        Check(!p.held, "until the hand opens");
        p.Offer({kTruck});
        p.allowed = false;
        p.For(300);
        Check(!p.Close(), "and nothing where the hand has something else to do");
    }
}

void Several() {
    Player p;
    p.Offer({kTruck, kWater, kRepair});
    p.For(300);
    Check(!p.pick.shown(), "a hand that hangs opens no list");
    p.Reach(-.2f);
    p.For(300);
    Check(p.pick.shown() && p.pick.shown()->count == 3 && p.pick.picked() == 0, "one that reaches out does, with the first picked");
    p.Slide(-.2f, -.27f);
    Check(p.pick.picked() == 0, "7 cm down is still the first");
    p.Slide(-.27f, -.32f);
    Check(p.pick.picked() == 1, "12 cm down is the second");
    p.Slide(-.32f, -.25f);
    Check(p.pick.picked() == 1, "5 cm up again, still on its side of the middle by a hair, stays");
    p.moves = 0;
    for (int i = 0; i < 40; ++i) p.Reach(i % 2 ? -.25f : -.27f), p.For(11);
    Check(!p.moves, "a hand that trembles about the middle does not flicker");
    p.Slide(-.25f, -.6f);
    Check(p.pick.picked() == 2, "far down is the last");
    p.Slide(-.6f, -.47f);
    Check(p.pick.picked() == 1, "and from there the way back counts at once, not from where the list ended");
    p.For(300);
    Check(p.Close() == core::kPadY, "the closing hand presses the picked one alone");
    Check(!p.pick.shown(), "and the list is gone");
    p.Open();
    Check(p.pick.shown() && p.pick.picked() == 0, "a new reach begins with the first");
    p.Put(1, .2f, -.7f, 0);
    p.For(50);
    Check(!p.pick.shown(), "and a hand that goes back closes the list");
}

void Safely() {
    // On the way over a prompt the hand closes by chance: the pick has to stand first.
    Player quick;
    quick.Offer({kTruck, kWater});
    quick.Reach(-.2f);
    quick.For(300);
    quick.Slide(-.2f, -.32f);
    Check(quick.pick.picked() == 1 && !quick.Close(), "a hand that has only just come to a prompt does not press it");

    auto shown = kRepair;
    shown.ready = false;
    Player enemy;
    enemy.Offer({kTruck, shown});
    enemy.Reach(-.2f);
    enemy.For(300);
    enemy.Slide(-.2f, -.33f);
    enemy.For(300);
    Check(enemy.pick.shown() && enemy.pick.picked() == 1 && !enemy.Close(), "a prompt that is not safe to press is shown and not pressed");
    Player comes;
    comes.Offer({kRepair});
    comes.Reach(-.2f);
    comes.For(300);
    comes.hands[1].curl = kFist;
    comes.For(66);
    comes.Offer({shown});
    comes.For(600);
    Check(!comes.all, "nor one that stops being safe while the hand closes");

    Player gone;
    gone.Offer({kTruck, kWater});
    gone.Reach(-.2f);
    gone.For(300);
    gone.Slide(-.2f, -.33f);
    gone.For(300);
    gone.Offer({kWater});
    gone.For(50);
    Check(!gone.pick.shown() && gone.Close() == core::kPadY, "the hand keeps its prompt when another one goes");
    Player lost;
    lost.Offer({kTruck, kWater});
    lost.Reach(-.2f);
    lost.For(300);
    lost.Offer({});
    lost.For(200);
    Check(!lost.pick.shown() && !lost.Close(), "a prompt that is gone is not pressed");
}

void OtherHand() {
    Player box;
    box.Offer({kTruck, kWater});
    box.hands[0].free = false;  // it carries a box, and the caller says that it is open
    box.Reach(-.2f);
    box.For(300);
    Check(box.pick.shown() && box.Close() == core::kPadX, "the free hand answers while the other one holds a box");
    Player fists;
    fists.Offer({kTruck});
    fists.hands[0].curl = kFist;
    fists.Reach(-.2f);
    fists.For(300);
    Check(!fists.Close(), "two fists answer nothing");
    Player cargo;
    cargo.Offer({kTruck, kWater});
    cargo.hands[1].free = false;
    cargo.Reach(-.2f);
    cargo.For(300);
    Check(!cargo.pick.shown() && !cargo.Close(), "nor does a hand beside a piece of cargo");
}

}  // namespace

int main() {
    One();
    Several();
    Safely();
    OtherHand();
    std::puts("prompt pick: ok");
}
