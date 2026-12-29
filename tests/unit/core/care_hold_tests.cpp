// Both hands on the base of the pod: what begins the care action, how the hands rock it, and what ends it.
#include "core/care_hold.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "care hold: %s\n", why);
    std::exit(1);
}

constexpr core::HandCurl kOpen{0, 0, 0}, kFist{0, 1, 1};

// A player and a game that offers its action while it is asked, begins it on the button and ends it on the other one.
struct Player {
    unsigned ms = 11;
    std::uint64_t now = 1000;
    core::Pose head{{}, {0, 1.6f, 0}};
    core::SignHands hands;
    core::CareHold care;
    core::CareWord game;
    bool gives = true, free = true, deaf = false;  // deaf: the game takes no end
    int starts = 0, stops = 0;
    bool started = false, stopped = false;
    float stick = 0, travel = 0;
    std::vector<float> answers;
    std::uint64_t runs = 0;
    unsigned delay = 0;  // milliseconds from the button to the action
    std::optional<std::uint64_t> pressed;

    explicit Player(unsigned step = 11) : ms(step) {
        game.least = 1, game.most = 5;
        for (std::size_t side = 0; side < 2; ++side) hands[side].curl = kOpen, hands[side].free = true;
        Rest();
    }
    void Put(std::size_t side, float out, float up, float ahead) {
        hands[side].grip = core::Pose{{}, head.position + core::Vec3{side ? out : -out, up, -ahead}};
    }
    void Both(float out, float up, float ahead) { for (std::size_t side = 0; side < 2; ++side) Put(side, out, up, ahead); }
    void Rest() { Both(.2f, -.7f, 0); }
    void Curl(core::HandCurl curl) { for (auto& hand : hands) hand.curl = curl; }
    void Frame() {
        now += ms;
        game.offered = care.asks() && gives && !game.active;
        const auto act = care.Follow(now, head, core::FloorAxesOf(head), hands, care.listens() ? game : core::CareWord{}, free);
        starts += act.start && !started;
        stops += act.stop && !stopped;
        started = act.start, stopped = act.stop;
        if (act.start && !game.active && !pressed) pressed = now;
        if (pressed && now - *pressed >= delay) game.active = true, runs = 0, pressed.reset();
        if (game.active) runs += ms;
        if (act.stop && runs > 2000 && !deaf) game.active = false;
        if (act.answer > 0) answers.push_back(act.answer);
        const float next = act.stick.value_or(0);
        travel += std::abs(next - stick);
        stick = next;
    }
    void For(unsigned total) { for (unsigned t = 0; t < total; t += ms) Frame(); }
    void Take() {
        Curl(kOpen);
        Both(.08f, -.70f, .20f);
        For(300);
        Curl(kFist);
    }
    // To and fro by `reach` metres each way, `beats` a second. Gives how far the stick travels in a second.
    float Rock(core::Vec3 way, float reach, float beats, unsigned total) {
        const auto from = std::array{hands[0].grip->position, hands[1].grip->position};
        travel = 0;
        for (unsigned t = 0; t < total; t += ms) {
            const float at = std::sin(2 * std::numbers::pi_v<float> * beats * static_cast<float>(t) / 1000) * reach;
            for (std::size_t side = 0; side < 2; ++side) hands[side].grip->position = from[side] + way * at;
            Frame();
        }
        return travel * 1000 / static_cast<float>(total);
    }
};

void Begins() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        Player p(ms);
        p.For(500);
        Check(!p.care.holds(), "arms that hang hold nothing");
        p.Take();
        p.For(500);
        Check(p.care.holds() && !p.starts, "the hands have it at once, and nothing begins before a while");
        p.For(400);
        Check(p.starts == 1 && p.care.active(), "held for a while, the action begins");
        Check(!p.care.asks(), "and an action that runs needs no offer");
        p.For(3000);
        Check(p.starts == 1 && !p.stops, "once, and it goes on while they hold");
    }
    for (const unsigned gap : {120u, 290u}) {  // one slow frame of the game at each part of it
        for (int part = 0; part < 3; ++part) {
            Player p;
            const auto slow = [&](int at) { if (part == at) p.now += gap - p.ms, p.Frame(); };
            p.For(500);
            p.Curl(kOpen), p.Both(.08f, -.70f, .20f), p.For(300);
            slow(0);
            p.Curl(kFist), p.For(400);
            slow(1);
            p.For(900);
            Check(p.starts == 1 && p.care.active(), "a slow frame leaves the hands at the pod");
            slow(2);
            p.For(1000);
            Check(p.care.active() && !p.stops, "and the action goes on");
        }
    }
}

void Stays() {
    const auto nothing = [](const char* why, auto change) {
        Player p;
        change(p);
        p.For(3000);
        Check(!p.starts && !p.care.holds(), why);
    };
    nothing("hands that arrive closed, as from a strap, say nothing", [](Player& p) {
        p.Both(.2f, -.45f, .18f);
        p.For(300);
        p.Curl(kFist);
        p.For(300);
        p.Both(.08f, -.70f, .20f);
    });
    nothing("hands on the straps say nothing", [](Player& p) { p.Both(.2f, -.45f, .18f); p.For(300); p.Curl(kFist); });
    nothing("hands at the hips say nothing", [](Player& p) { p.Both(.28f, -.70f, 0); p.For(300); p.Curl(kFist); });
    nothing("hands that hang say nothing", [](Player& p) { p.For(300); p.Curl(kFist); });
    nothing("one hand says nothing", [](Player& p) { p.Take(); p.hands[0].curl = kOpen; });
    nothing("a hand that holds something says nothing", [](Player& p) { p.hands[1].free = false; p.Take(); });
    nothing("a player who walks says nothing", [](Player& p) { p.free = false; p.Take(); });
    nothing("without the game's offer the hands are the player's again", [](Player& p) { p.gives = false; p.Take(); });
    Player p;
    p.Take();
    p.For(500);
    p.Both(.2f, -.45f, .18f);
    p.For(100);
    Check(!p.care.holds(), "hands that go up to the straps hold those");
    p.For(2000);
    Check(!p.starts, "and begin nothing");
    p.Take();
    for (int i = 0; i < 20; ++i) {
        p.Both(.08f, i % 2 ? -.66f : -.76f, .20f);
        p.For(200);
    }
    Check(!p.starts, "hands that move about are not still");
}

// The eyes go ahead and down as he looks at his hands, and the head says no direction when it looks straight down.
void LooksDown() {
    for (const float degrees : {0.f, 35.f, 60.f, 80.f}) {
        Player p;
        p.Take();
        const auto hands = p.hands;
        p.Curl(kOpen);
        p.For(300);
        const auto look = [&](float down) {
            const float a = -down * std::numbers::pi_v<float> / 180;
            const core::Quat turned{std::sin(a / 2), 0, 0, std::cos(a / 2)};
            // The eyes go around the pivot of the neck, 8 cm behind them and 7.5 cm below.
            p.head = {turned, core::Vec3{0, 1.6f - .075f, .08f} + core::Rotate(turned, {0, .075f, -.08f})};
        };
        look(degrees);
        p.hands[0].grip = hands[0].grip, p.hands[1].grip = hands[1].grip;
        for (auto& hand : p.hands) hand.grip->position.y += .08f;  // high in the place, where a head that goes down reaches first
        p.For(2000);
        p.Curl(kFist);
        p.For(300);
        look(degrees < 50 ? 70.f : 0.f);
        p.For(700);
        Check(p.starts == 1, "it begins whether he looks ahead or at his hands, also when he looks elsewhere as he holds");
    }
    Player leans;
    leans.Take();
    leans.For(300);
    leans.head.position = leans.head.position + core::Vec3{0, -.10f, -.25f};
    leans.For(700);
    Check(leans.starts == 1, "or bends over them");
}

void Rocks() {
    for (const unsigned ms : {8u, 11u, 33u}) for (const core::Vec3 way : {core::Vec3{0, 1, 0}, core::Vec3{1, 0, 0}, core::Vec3{0, 0, 1}}) {
        Player p(ms);
        p.Take();
        p.For(1000);
        p.travel = 0;
        p.For(2000);
        Check(p.travel < .02f, "hands at rest rock nothing");
        p.Rock(way, .04f, .8f, 1250);
        for (const auto& [reach, beats] : {std::pair{.03f, .7f}, {.05f, .8f}, {.08f, 1.f}, {.10f, 1.5f}}) {
            const float pace = p.Rock(way, reach, beats, 5000);
            Check(pace > 1.15f && pace < 4.6f, "a rock in any direction is a good one for the game");
        }
        p.Rock(way, .20f, 2.5f, 1200);
        Check(p.Rock(way, .20f, 2.5f, 4000) > 5, "and a shake is too hard");
        Check(p.starts == 1 && !p.stops, "none of it ends the action");
    }
    Player tilts;
    tilts.Take();
    tilts.For(1000);
    const auto from = std::array{tilts.hands[0].grip->position, tilts.hands[1].grip->position};
    const auto tilt = [&](unsigned total) {
        tilts.travel = 0;
        for (unsigned t = 0; t < total; t += tilts.ms) {
            const float at = std::sin(2 * std::numbers::pi_v<float> * .8f * static_cast<float>(t) / 1000) * .05f;
            tilts.hands[0].grip->position = from[0] + core::Vec3{0, at, 0};
            tilts.hands[1].grip->position = from[1] - core::Vec3{0, at, 0};
            tilts.Frame();
        }
        return tilts.travel / (static_cast<float>(total) / 1000);
    };
    tilt(1250);
    const float pace = tilt(5000);
    Check(pace > 1.15f && pace < 4.6f, "one hand up as the other goes down is a rock as good as any");
    Player p;
    p.game.least = p.game.most = 0;
    p.Take();
    p.For(1000);
    p.Rock({0, 1, 0}, .05f, .8f, 1250);
    Check(p.Rock({0, 1, 0}, .05f, .8f, 4000) > .5f, "the stick rocks even when the game's limits are not known");
}

// The pod answers each way of a good rock, less as it calms.
void Answers() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        Player p(ms);
        p.Take();
        p.For(3000);
        Check(p.answers.empty(), "hands at rest feel nothing");
        // His own rock on 22 December: 35 cm up and ahead, some 0.65 s each way.
        p.Rock({0, .75f, -.66f}, .16f, .75f, 8000);
        Check(p.answers.size() >= 10 && p.answers.size() <= 13, "every way of his rock is answered once");
        Check(p.answers.front() > .25f && p.answers.back() < p.answers.front() * .5f && p.answers.back() > .05f, "softer and softer, never nothing");
        for (std::size_t i = 1; i < p.answers.size(); ++i) Check(p.answers[i] < p.answers[i - 1], "each a little less than the one before");
        p.answers.clear();
        p.Rock({0, 1, 0}, .20f, 2.5f, 1200);
        p.answers.clear();
        p.Rock({0, 1, 0}, .20f, 2.5f, 4000);
        Check(p.answers.empty(), "a shake is not answered");
    }
    Player gentle;
    gentle.Take();
    gentle.For(1000);
    gentle.Rock({1, 0, 0}, .03f, .7f, 5000);
    Check(gentle.answers.size() >= 5, "a small and gentle rock is");
    Player trembles;
    trembles.Take();
    trembles.For(1000);
    trembles.Rock({1, 0, 0}, .008f, 4, 4000);
    Check(trembles.answers.empty(), "hands that tremble rock nothing");
}

void Ends() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        Player p(ms);
        p.Take();
        p.For(4000);
        p.hands[0].curl = kOpen;
        p.For(1000);
        Check(!p.stops, "one open hand ends nothing");
        p.Curl(kFist);
        p.For(300);
        p.Curl(kOpen);
        p.For(200);
        Check(!p.stops, "nor do two for a blink");
        p.For(1000);
        Check(p.stops == 1 && !p.game.active && !p.care.asks(), "both open end it with one press");
        p.For(1000);
        Check(!p.care.holds() && p.stops == 1, "and it stays ended");
        p.Take();
        p.For(1000);
        Check(p.starts == 2, "and it can begin again");
        p.Curl(kOpen);
        p.For(3000);
        Check(p.stops > 2 && !p.game.active, "an end that comes too early is asked for until the game takes it");
    }
    Player stuck;
    stuck.For(20000);
    Check(!stuck.care.leaves(), "hands that never held have nothing to leave");
    stuck.Take();
    stuck.For(1500);
    Check(stuck.game.active, "it runs");
    stuck.deaf = true;
    stuck.For(20000);
    Check(!stuck.care.leaves(), "hands that hold leave nothing");
    stuck.Curl(kOpen);
    stuck.For(10000);
    Check(stuck.stops > 10 && !stuck.care.leaves(), "the game's own button has its time");
    stuck.For(7000);
    Check(stuck.care.leaves(), "an action that does not take it is to be ended without it");
    stuck.game.active = false;
    stuck.For(1000);
    Check(!stuck.care.leaves(), "until it is over");
    Player p;
    p.Take();
    p.For(1500);
    p.game.active = false;
    p.gives = false;
    p.For(1000);
    Check(p.care.holds() && !p.care.asks(), "hands that go on holding after the game ended it pull no strap");
    p.hands[1].curl = kOpen;
    p.For(50);
    Check(!p.care.holds(), "until one of them opens, which can then take a strap");
}

// The hands are his own at once when he needs them: he falls, walks off or draws a gun.
void GivesBack() {
    const auto after = [](unsigned ms, unsigned delay, auto change, const char* why) {
        Player p;
        p.delay = delay;
        p.Take();
        p.For(ms);
        change(p);
        Check(p.care.holds(), "the hands hold the pod");
        p.free = false;
        p.For(22);
        Check(!p.care.holds(), why);
        p.For(3000);
        Check(!p.care.holds() && p.starts <= 1, "and go on being his");
    };
    after(300, 0, [](Player&) {}, "while he waits for it to begin");
    after(800, 60000, [](Player&) {}, "when the button is pressed");
    after(1500, 0, [](Player& p) { p.game.active = p.gives = false; }, "when the game has just cut the action");
    after(1500, 0, [](Player& p) { p.game.active = p.gives = false; p.For(1000); }, "and later, with the hands still closed");
}

void NoOldOpening() {
    Player p;
    p.Both(.08f, -.70f, .20f);
    p.For(300);
    p.free = false;  // he walks off
    p.For(50);
    p.Curl(kFist);
    p.Rest();
    p.For(5000);
    p.Both(.08f, -.70f, .20f);
    p.free = true;
    p.For(3000);
    Check(!p.starts && !p.care.holds(), "hands that closed on the way are not the ones that opened there before it");
}

void AlwaysEnds() {
    Player early;
    early.delay = 300;
    early.Take();
    while (!early.starts) early.Frame();
    early.Curl(kOpen);
    early.For(4000);
    Check(early.runs && early.stops && !early.game.active, "hands that open as it begins end it too");
    for (const bool open : {true, false}) {
        Player p;
        p.Take();
        p.For(3000);
        for (int i = 0; i < 400; ++i) p.now += p.ms, p.care.Pause();
        Check(p.game.active && !p.care.holds(), "a menu has the hands for itself");
        if (open) p.Curl(kOpen);
        p.For(600);
        Check(p.game.active != open && p.starts == 1, "after a menu open hands end it, and closed ones go on");
    }
    Player gone;
    gone.Take();
    gone.For(3000);
    gone.care.Pause();
    gone.now += 5000;
    gone.game.active = gone.gives = false;
    gone.For(22);
    Check(!gone.care.holds() && !gone.care.listens(), "an action that ended in the menu is forgotten");
}

void NotForLong() {
    Player p;
    p.gives = false;
    p.Take();
    for (int i = 0; i < 32; ++i) {
        p.Both(.08f, i % 2 ? -.66f : -.75f, .20f);
        p.For(100);
    }
    Check(!p.care.holds(), "hands that keep moving wait no longer than the others");
    Player half;
    half.Take();
    while (!half.starts) half.Frame();
    half.For(100);
    half.Curl(kOpen);
    half.For(260);
    half.Curl({0, .42f, 0});
    half.For(1500);
    Check(half.stops >= 3, "a grip that is half open presses the button again and again, and does not lean on it");
}

void Words() {
    const auto word = core::ReadCareWord(R"({"ok": true, "offered": false, "active": true, "pace": 1.5, "least": 0.75, "most": 4})");
    Check(!word.offered && word.active && word.least == .75f && word.most == 4, "the game's word is read");
    Check(core::ReadCareWord(R"({"ok": true, "offered": true, "active": false})").offered, "an offer without limits is one");
    const auto refused = core::ReadCareWord(R"({"ok": false, "offered": true, "active": true})");
    Check(!refused.offered && !refused.active, "a refusal says nothing");
}

}  // namespace

int main() {
    Begins();
    Stays();
    LooksDown();
    Rocks();
    Answers();
    Ends();
    GivesBack();
    NoOldOpening();
    AlwaysEnds();
    NotForLong();
    Words();
    return 0;
}
