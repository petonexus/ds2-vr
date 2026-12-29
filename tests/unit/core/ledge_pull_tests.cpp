// A hand takes an edge that the game would climb onto, and only a pull down of a hand that closed there asks for the climb.
#include "core/ledge_pull.h"

#include <cstdio>

#include "core/body_request.h"
#include "core/put_away.h"
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_edge_pulls.h"
#endif

namespace {

int failures = 0;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ledge pull: %s\n", why);
    ++failures;
}

// An edge from left to right in front of the player, a little below the eyes.
struct Climber {
    core::LedgePull pull;
    std::optional<core::Ledge> ledge{{{0, -.30f, -.45f}, {1, 0, 0}, false}};
    core::GripSample hands{};
    std::uint64_t now = 5000;
    unsigned ms = 11, pressed_ms = 0, presses = 0;
    bool pressing = false, both = false, supports = false, aims = false;
    core::HandsHold out = core::HandsHold::Nothing;

    Climber() {
        for (const std::size_t side : {0u, 1u}) {
            hands.grips[side] = core::Pose{{}, {side ? .25f : -.25f, -.28f, -.42f}};
            hands.curls[side].grip = 0;
        }
        Wait(60);
    }
    core::Vec3& At(std::size_t side) { return hands.grips[side]->position; }
    void Close(std::size_t side, float grip = 1) { hands.curls[side].grip = grip; }
    void Frame() {
        now += ms;
        const bool press = pull.Step(now, hands, ledge, {both, out, supports, aims});
        presses += press && !pressing;
        pressed_ms += press ? ms : 0;
        pressing = press;
    }
    void Wait(unsigned time) { for (unsigned at = 0; at < time; at += ms) Frame(); }
    void Down(std::size_t side, float metres, int frames = 20) {
        for (int i = 0; i < frames; ++i) At(side).y -= metres / static_cast<float>(frames), Frame();
    }
};

void APullClimbs() {
    for (const unsigned ms : {8u, 11u, 14u, 28u}) {
        for (const std::size_t side : {0u, 1u}) {
            Climber c;
            c.ms = ms;
            c.Close(side);
            c.Wait(400);
            Check(c.pull.holding() == 1u << side, "a hand that closes at the edge holds it");
            Check(c.pull.TakeClick(side) && !c.pull.TakeClick(side), "and feels it once");
            Check(!c.presses, "holding alone climbs nothing");
            c.Down(side, .20f);
            c.Wait(600);
            Check(c.presses == 1, "one pull asks once, however long the hand stays closed");
            Check(c.pressed_ms >= 90 && c.pressed_ms <= 150, "with a short press");
            c.Close(side, 0);
            c.Wait(60);
            Check(!c.pull.holding(), "the open hand lets go");
        }
    }
}

void OnlyAHandThatClosesThere() {
    const auto takes = [](auto way) {
        Climber c;
        way(c);
        c.Wait(100);
        c.Down(1, .25f);
        c.Wait(100);
        return c.presses != 0;
    };
    Check(takes([](Climber& c) { c.Close(1); }), "the plain pull");
    Check(takes([](Climber& c) { c.At(1).x = .55f, c.Close(1); }), "also further along the edge");
    Check(!takes([](Climber&) {}), "an open hand that goes down");
    Check(!takes([](Climber& c) { c.At(1).z = -.15f, c.Close(1); }), "a hand that closes before it reaches the edge");
    Check(!takes([](Climber& c) { c.At(1).x = .95f, c.Close(1); }), "beyond the known part of the edge");
    Check(!takes([](Climber& c) { c.ledge.reset(), c.Wait(300), c.Close(1); }), "with nothing to climb");
    Check(!takes([](Climber& c) { c.ledge->climbing = true, c.Close(1); }), "while he already climbs");
    Check(!takes([](Climber& c) { c.hands.paused = 2, c.Close(1); }), "a grip that the controller does not report");
    Check(!takes([](Climber& c) {
        c.At(1) = {.25f, -.9f, -.1f}, c.Close(1), c.Wait(60), c.At(1) = {.25f, -.28f, -.42f};
    }), "a fist that comes to the edge already closed");
    Check(!takes([](Climber& c) { c.Close(1), c.Wait(60), c.At(1).y += .12f, c.Wait(30), c.At(1).y -= .12f, c.At(1).y += .16f; }),
          "a hand that went up first pulls from where it closed");
}

void ATremorIsNoPull() {
    Climber c;
    c.Close(0), c.Close(1);
    for (int i = 0; i < 200; ++i) {
        c.At(0).y += i % 2 ? .04f : -.04f;
        c.At(1).y += i % 2 ? -.04f : .04f;
        c.Frame();
    }
    Check(c.pull.holding() == 3 && !c.presses, "both hands rest on the edge without climbing");
}

void WhatEndsTheHold() {
    const auto after = [](auto way) {
        Climber c;
        c.Close(1);
        c.Wait(60);
        way(c);
        return c;
    };
    Check(after([](Climber& c) { c.ledge.reset(), c.Wait(100); }).pull.holding() == 2, "one missing word of the game does not");
    Check(after([](Climber& c) { c.ledge.reset(), c.Wait(1200); }).pull.holding() == 2, "nor does an offer that comes and goes");
    Check(!after([](Climber& c) { c.ledge.reset(), c.Wait(1700); }).pull.holding(), "the end of the offer does");
    Check(!after([](Climber& c) { c.At(1).z = .1f, c.Wait(30); }).pull.holding(), "a hand far from its drawn one does");
    Check(after([](Climber& c) { c.hands.grips[1].reset(), c.Wait(200); }).pull.holding() == 2, "a hand lost for a moment does not");
    Check(!after([](Climber& c) { c.hands.grips[1].reset(), c.Wait(400); }).pull.holding(), "a hand lost for longer does");
    Check(!after([](Climber& c) { c.now += 1000, c.Frame(); }).pull.holding(), "a pause of the headset does");
    Check(!after([](Climber& c) { c.pull.Interrupt(); }).pull.holding(), "and a menu does");
    auto back = after([](Climber& c) { c.ledge.reset(), c.Wait(1700), c.ledge = core::Ledge{{0, -.30f, -.45f}, {1, 0, 0}, false}; });
    back.Wait(60);
    back.Down(1, .25f);
    Check(!back.presses, "a hand that lost the edge has to open before it takes it again");
}

void HisHandsStoppedShort() {
    const core::Ledge high{{0, .40f, -.95f}, {1, 0, 0}, false};
    struct Try { std::size_t side; float right, up, ahead, pull; };
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_short_reaches.inl"
#else
    constexpr Try tries[]{{0, -.2f, .4f, .55f, .2f}, {1, .2f, .4f, .55f, .2f}};
    constexpr float kWidths[]{.12f, .2f}, kLevels[]{.2f, -.3f};
    const auto on_straps = [](Climber& c, float x) {
        c.At(0) = {-x, -.2f, -.05f}, c.At(1) = {x, -.2f, 0};
    };
#endif
    for (const auto& t : tries) {
        Climber c;
        c.ledge = high;
        c.At(t.side) = {t.right, t.up, -t.ahead};
        c.Wait(60);
        Check(high.Within(c.At(t.side)) >= .3f, "the edge says that the hand can take it");
        c.Close(t.side);
        c.Wait(500);
        Check(c.pull.holding() == 1u << t.side && !c.presses, "the hand takes the edge, and that alone climbs nothing");
        c.Down(t.side, t.pull);
        c.Wait(200);
        Check(c.presses == 1, "his own pull climbs");
    }
    // Both hands on the straps, with an edge ahead.
    for (const float x : kWidths) for (const float up : kLevels) {
        Climber c;
        c.ledge = core::Ledge{{0, up, -.60f}, {1, 0, 0}, false};
        on_straps(c, x);
        c.Wait(60);
        c.Close(0), c.Close(1);
        c.Wait(60);
        c.Down(0, .2f), c.Down(1, .2f);
        Check(!c.pull.holding() && !c.presses && !(c.ledge->Within(c.At(1)) > 0), "hands on the straps take no edge");
    }
    float before = 0;
    for (float ahead = .30f; ahead < .95f; ahead += .01f) {
        const float now = high.Within({.1f, .38f, -ahead});
        Check(now >= before, "the nearer the hand the surer the hold");
        before = now;
    }
    Check(before == 1, "and it is certain at the edge");
}

void AnOfferThatFlickers() {
    Climber c;
    c.Close(1);
    c.Wait(60);
    const auto edge = c.ledge;
    c.ledge.reset();
    c.Down(1, .25f);
    c.Wait(400);
    Check(!c.presses && c.pull.holding() == 2, "nothing is pressed while the game offers nothing");
    c.ledge = edge;
    c.Wait(200);
    Check(c.presses == 1, "and the pull counts as soon as it does again");
}

void WithBothHands() {
    for (const std::size_t first : {0u, 1u}) {
        Climber c;
        c.both = true;
        c.Close(first);
        c.Wait(60);
        c.Down(first, .30f);
        c.Wait(300);
        Check(c.pull.holding() == 1u << first && !c.presses, "one hand holds and climbs nothing");
        c.Close(1 - first);
        c.Wait(300);
        Check(c.pull.holding() == 3 && !c.presses, "nor does the other one before it pulls");
        c.Down(1 - first, .20f);
        c.Wait(200);
        Check(c.presses == 1, "both pulls together climb once");
    }
}

struct Try { std::size_t side; float right, up, ahead, edge_up; };
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_ledge_poses.inl"
#else
constexpr Try kTries[]{{0, -.2f, .15f, .5f, .15f}, {1, .2f, .15f, .5f, .15f}};
constexpr core::Vec3 kThrows[]{{.20f, -.15f, -.10f}, {.25f, -.3f, -.15f}};
#endif

void WithAGrenadeInTheHand() {
    const auto edge = [](float up) { return core::Ledge{{0, up, -.80f}, {1, 0, 0}, false}; };
    for (const auto& t : kTries) {
        Climber c;
        c.ledge = edge(t.edge_up);
        c.At(t.side) = {t.right, t.up, -t.ahead};
        c.Wait(60);
        Check(c.pull.Nears(t.side), "the empty hand is where it can take the edge");
        c.Close(t.side);
        c.Down(t.side, .15f);
        c.Wait(200);
        Check(c.pull.holding() == 1u << t.side && c.presses == 1, "takes it and climbs");
        // One that has a grenade might as well throw it from there.
        Climber armed;
        armed.out = core::HandsHold::Grenade;
        armed.ledge = edge(t.edge_up);
        armed.At(1) = {t.right, t.up, -t.ahead};
        armed.Wait(60);
        if (armed.ledge->Off(armed.At(1)) > .21f) Check(!armed.pull.Nears(1), "a hand with a grenade in it has to come nearer");
    }
    for (const auto& at : kThrows) for (const float up : {-.6f, -.35f, 0.f, .5f}) for (const float ahead : {-.80f, -.45f}) {
        Climber c;
        c.out = core::HandsHold::Grenade;
        c.ledge = edge(up);
        c.ledge->at.z = ahead;
        c.At(1) = at;
        c.Wait(60);
        c.Close(1);
        c.Down(1, .30f);
        Check(!c.pull.holding() && !c.pull.PutsAway(), "a hand that closes for a throw takes no edge behind the grenade");
    }
}

#ifdef DS2VR_WITH_REPLAYS
// Every pull of his, with nothing in the hand, with a gun, and with a grenade, at an edge under that hand.
void HisPulls(const std::vector<recorded::Pull>& pulls, unsigned climbs) {
    using enum core::HandsHold;
    for (const auto& pull : pulls) for (const auto out : {Nothing, Gun, Grenade}) for (const unsigned gone : {450u, 1130u}) {
        Climber c;
        c.out = out;
        c.ledge = core::Ledge{c.At(pull.side) + core::Vec3{0, -.05f, 0}, {1, 0, 0}, false};
        c.Wait(60);
        const auto start = c.now;
        const float from = c.At(pull.side).y;
        std::uint64_t asked = 0;
        int down = 0, asked_at = 0;
        for (std::size_t i = 1; i < pull.path.size() + 200; ++i) {
            const auto& moment = pull.path[std::min(i, pull.path.size()) - 1];
            c.At(pull.side).y = from - static_cast<float>(moment.down) / 1000;
            c.Close(pull.side, static_cast<float>(moment.grip) / 100);
            down = std::max(down, moment.down);
            const auto until = i <= pull.path.size() ? start + moment.ms : c.now + 11;
            do {
                c.Frame();
                if (!asked && out != Nothing && c.pull.PutsAway()) asked = c.now, asked_at = down;
                if (asked && c.now - asked >= gone) c.out = Nothing;
            } while (c.now < until);
        }
        Check(c.presses == climbs, climbs ? "each pull of his climbs, once" : "a hand that came back up climbs nothing");
        if (out != Nothing) Check(asked && asked_at >= 40 && asked - start < (pull.side ? 620u : 2000u), "and what is out goes away with it, not before");
        if (c.presses != climbs) std::fprintf(stderr, "  the pull of %s, side %zu\n", pull.voice, pull.side);
    }
}

// The gun is over the rock that he hides behind, and he squeezes to aim.
void HisSqueezes() {
    int taken = 0;
    for (const auto& squeeze : recorded::kSqueezes) {
        Climber c;
        c.out = core::HandsHold::Gun;
        c.Wait(60);
        c.Close(1);
        const auto start = c.now;
        const float from = c.At(1).y;
        bool away = false, waits = true;
        while (c.now - start < 1500) {
            const auto ms = static_cast<float>(c.now - start);
            const auto soon = static_cast<float>(squeeze.soon), late = static_cast<float>(squeeze.late);
            c.At(1).y = from - (ms < 300 ? soon * ms / 300 : std::min(late, soon + (late - soon) * (ms - 300) / 300)) / 1000;
            c.Frame();
            away |= c.pull.PutsAway();
            if (c.now - start < 290) waits &= c.pull.Weighs() && !c.pull.holding();
            else if (c.now - start > 320 && !away) waits &= !c.pull.Weighs() && !c.pull.holding();
        }
        Check(waits, "the squeeze waits for a third of a second and is given back, with the glove on the gun all the time");
        Check(!c.presses, "and climbs nothing");
        taken += away;
    }
    Check(taken <= 1, "his aim keeps the gun");
}
#endif

// Fingers and hands as he closes them. The finger ran 33 to 71 ms ahead of the grip nine times. Alone and with a gun out it pulled for 133 ms or more.
void HowLongAFingerWaits() {
    const auto waits = [](unsigned down_ms, std::optional<unsigned> grip_after, bool weighs_from_start = true) {
        core::FingerWait finger;
        unsigned held_back = 0, let_through = 0;
        for (unsigned ms = 0; ms < 1000; ms += 11) {
            const bool down = ms >= 110 && ms < 110 + down_ms, weighs = weighs_from_start || ms >= 220;
            if (finger.Step(5000 + ms, down, weighs, grip_after && ms >= 110 + *grip_after ? .6f : 0)) held_back += 11;
            else if (down) let_through += 11;
        }
        return std::pair{held_back, let_through};
    };
    for (const unsigned lead : {33u, 34u, 39u, 67u, 71u}) Check(waits(600, lead).first >= 290, "a finger that the hand follows waits as long as the squeeze");
    for (const unsigned tap : {133u, 150u, 170u}) Check(waits(tap, {}).first <= 88 && waits(tap, {}).second >= 40, "a tap of the finger alone gets through");
    Check(waits(600, 222).first <= 88, "a hand that closes later is another matter");
    Check(!waits(600, {}, false).first, "and a pull that began before the edge goes on");
}

void AHalfClosedHand() {
    Climber c;
    c.out = core::HandsHold::Gun;
    c.Wait(60);
    c.Close(1, .62f);
    Check(c.pull.Weighs(), "it may still be closing");
    c.Wait(320);
    Check(!c.pull.Weighs() && !c.pull.holding(), "but one that stays so aims");
}

void TheLeftHandRests() {
    Climber c;
    c.out = core::HandsHold::Gun;
    c.Close(0);
    c.Wait(3000);
    Check(c.pull.holding() == 1 && !c.pull.PutsAway() && !c.presses, "an empty hand rests on the edge, and the gun stays out");
    c.aims = true;
    c.Down(0, .10f, 60);
    Check(c.pull.holding() == 1 && !c.pull.PutsAway(), "also while he aims over the rock and sinks a little");
    c.aims = false;
    c.Down(0, .03f);
    Check(!c.pull.PutsAway(), "until");
    c.Down(0, .02f);
    Check(c.pull.PutsAway(), "it pulls");
}

void AnAnswerAfterTheHandHasOpened() {
    for (const bool offered : {true, false}) {
        Climber c;
        c.out = core::HandsHold::Gun;
        c.Wait(60);
        c.Close(1);
        c.Down(1, .15f);
        c.Close(1, 0);
        c.Wait(100);
        Check(!c.pull.holding() && c.pull.PutsAway() && !c.presses, "a short pull still puts the gun away");
        if (!offered) c.ledge.reset();
        c.Wait(offered ? 700 : 1600);
        c.out = core::HandsHold::Nothing;
        c.ledge = core::Ledge{{0, -.30f, -.45f}, {1, 0, 0}, false};
        c.Wait(1000);
        Check(c.presses == (offered ? 1u : 0u) && (!offered || c.pressed_ms < 140), "and climbs once it has gone, if the edge is still there");
        Check(!c.pull.Busy(), "and that is all");
    }
}

// The same reaches as if a gun had been out. The right hand has it, the left one is as empty as ever.
void BesideAGun() {
    struct Reach { float right, up, ahead, edge_up; };
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_ledge_gun.inl"
#else
    constexpr Reach lefts[]{{-.2f, .15f, .5f, .15f}}, rights[]{{.2f, .15f, .5f, .15f}};
    constexpr core::Vec3 kForeEnd[]{{-.2f, -.2f, -.6f}, {.15f, -.1f, -.4f}};
    constexpr core::Vec3 kAimingHand{.20f, -.18f, -.25f};
#endif
    const auto edge = [](float up) { return core::Ledge{{0, up, -.80f}, {1, 0, 0}, false}; };
    for (const auto& t : lefts) {
        Climber c;
        c.out = core::HandsHold::Gun;
        c.ledge = edge(t.edge_up);
        c.At(0) = {t.right, t.up, -t.ahead};
        c.Wait(60);
        Check(c.pull.Nears(0), "the empty hand is where it can take the edge");
        c.Close(0);
        c.Wait(200);
        Check(c.pull.holding() == 1 && !c.pull.PutsAway(), "it has the edge, and the gun stays");
        c.Down(0, .15f);
        c.Wait(700);
        Check(c.pull.PutsAway() && !c.presses, "until it pulls, and the climb waits for the gun to go");
        c.out = core::HandsHold::Nothing;
        c.Wait(200);
        Check(c.presses == 1, "and climbs once it has gone");
    }
    for (const auto& t : rights) {
        const auto ledge = edge(t.edge_up);
        const core::Vec3 at{t.right, t.up, -t.ahead};
        const float light = ledge.Light(at, core::HandsHold::Gun);
        Check(!(ledge.Within(at, core::HandsHold::Gun) > 0), "the hand with the gun has to come closer");
        Check(light > .07f && light < .3f && light < ledge.Light(at, core::HandsHold::Nothing), "but the edge lights up already, faintly");
        Check(ledge.Light(ledge.Nearest(at) + core::Vec3{0, .1f, 0}, core::HandsHold::Gun) == 1, "and in full where it can take it");
    }
    // The rock lies under the hand that supports the gun.
    for (const core::Vec3 at : kForeEnd) {
        Climber c;
        c.out = core::HandsHold::Gun;
        c.supports = true;
        c.ledge = core::Ledge{at + core::Vec3{0, -.05f, 0}, {1, 0, 0}, false};
        c.At(0) = at;
        c.At(1) = kAimingHand;
        c.Wait(60);
        Check(!c.pull.Nears(0), "a hand at the gun has no business with the rock");
        c.Close(0);
        c.Down(0, .15f);
        c.Wait(100);
        Check(!c.pull.holding() && !c.presses, "and takes the gun");
    }
}

void WithAGunInTheHand() {
    Climber c;
    c.out = core::HandsHold::Gun;
    c.Wait(60);
    Check(c.pull.Nears(1) && c.ledge->Within(c.At(1), c.out) == 1, "a hand that lies on the edge can take it");
    c.Close(1);
    Check(!c.pull.holding() && !c.pull.TakeClick(1), "but may just as well aim");
    c.Down(1, .20f);
    Check(c.pull.TakeClick(1) && !c.pull.TakeClick(1), "it feels the edge as it pulls");
    c.Wait(900);
    Check(c.pull.holding() == 2 && c.pull.PutsAway() && !c.presses, "and holds while the gun goes away");
    c.out = core::HandsHold::Nothing;
    c.Wait(300);
    Check(c.presses == 1, "and the pull climbs after that");
    // The gun's hand over the rock that he hides behind, as he aims.
    for (const core::Vec3 at : {core::Vec3{.20f, -.12f, -.45f}, core::Vec3{.15f, -.15f, -.40f}, core::Vec3{.20f, -.40f, -.20f}}) {
        Climber aim;
        aim.out = core::HandsHold::Gun;
        aim.At(1) = at;
        aim.Wait(60);
        Check(!aim.pull.Nears(1), "a gun beside the edge");
        aim.Close(1);
        aim.Wait(60);
        Check(!aim.pull.holding(), "is aimed");
    }
}

void OneTapPutsItAway() {
    core::PutAway put;
    unsigned presses = 0, held = 0;
    bool last = false;
    const auto run = [&](std::uint64_t from, std::uint64_t to, bool wanted) {
        for (auto now = from; now < to; now += 11) {
            const bool press = put.Step(now, wanted);
            presses += press && !last, held += press ? 11 : 0, last = press;
        }
    };
    // The slowest gun was away 1.13 s after the press. The same button takes a gun out, so a second press that comes too soon would.
    run(5000, 6700, true);
    Check(presses == 1 && held >= 100 && held <= 140, "one short press, and time for the slowest gun to go away");
    run(6700, 7000, true);
    Check(presses == 2, "another one if it is still out");
    run(7000, 12000, true);
    Check(presses == 3, "and no more than three");
    run(12000, 12100, false);
    run(12100, 12200, true);
    Check(presses == 4, "the next one starts over");
}

void TheClimbItself() {
    Climber c;
    c.Close(1);
    c.Wait(60);
    c.Down(1, .14f);
    Check(c.pressing, "the press begins");
    c.ledge->climbing = true;
    c.Frame();
    Check(!c.pressing && c.pull.holding() == 2, "and ends as soon as he climbs, with the hand still on the edge");
    for (int i = 0; i < 40; ++i) c.ledge->at.y -= .02f, c.Frame();
    Check(!c.pull.holding() && c.presses == 1, "the edge that he passes slips out of the hand");
}

void TheGunInTheReply() {
    const auto read = [](const char* gun) { return core::GunShapeOf(std::string(R"({"ok": true, "weapon": true, "vehicle": false, )") + gun + "}"); };
    using enum core::GunShape;
    Check(read(R"("firearm": 34, "sight": false, "long_gun": true, "launcher": false)") == Long, "a rifle");
    Check(read(R"("firearm": 12, "sight": false, "long_gun": false, "launcher": false)") == Pistol, "a pistol");
    Check(read(R"("firearm": 50, "sight": false, "long_gun": true, "launcher": true, "upright_handle": true)") == Handle, "a launcher");
    Check(read(R"("firearm": 60, "sight": true, "long_gun": true, "launcher": false, "heavy_gun": true)") == Heavy, "a gun that hangs from the fist");
    Check(read(R"("cord": true)") == Cord, "the cord");
    Check(!read(R"("firearm_unready": 34)") && !read(R"("grenade": 401)"), "nothing while no gun is ready");
}

void TheReply() {
    const auto read = [](const char* ledge, const char* rest = R"("weapon": false, "vehicle": false)") {
        return core::LedgeBefore(std::string(R"({"ok": true, )") + rest + ledge + "}");
    };
    const auto ledge = read(R"(, "ledge": [0.1,-0.25,-0.5,0.6,0,0.8], "ledge_climb": false)");
    Check(ledge && ledge->at.y == -.25f && ledge->along.z == .8f && !ledge->climbing, "the edge as the arms report it");
    const auto climbing = read(R"(, "ledge": [0.1,-0.25,-0.5,1,0,0], "ledge_climb": true)");
    Check(climbing && climbing->climbing, "and the climb");
    constexpr auto good = R"(, "ledge": [0.1,-0.25,-0.5,1,0,0], "ledge_climb": false)";
    Check(!read(""), "no edge in an ordinary reply");
    Check(read(good, R"("weapon": true, "vehicle": false)").has_value(), "also with a weapon out, which goes away first");
    Check(!read(good, R"("vehicle": false)"), "none while nobody knows whether one is");
    Check(!read(good, R"("weapon": false, "vehicle": true)"), "none on a ride");
    for (const char* bad : {R"(, "ledge": [0.1,-0.25,-0.5,1,0])", R"(, "ledge": [0.1,-0.25,nan,1,0,0])", R"(, "ledge": [0.1,-0.25,-0.5,2,0,0])",
                            R"(, "ledge": [90,-0.25,-0.5,1,0,0])", R"(, "ledge": [0.1,-0.25)"})
        Check(!read(bad), "none from numbers that are no edge");
    Check(!core::LedgeBefore(R"({"ok": false, "weapon": false, "vehicle": false, "ledge": [0.1,-0.25,-0.5,1,0,0]})"), "nor from a refusal");
}

}  // namespace

int main() {
    APullClimbs();
    OnlyAHandThatClosesThere();
    ATremorIsNoPull();
    WhatEndsTheHold();
    HisHandsStoppedShort();
    AnOfferThatFlickers();
    WithBothHands();
    WithAGrenadeInTheHand();
#ifdef DS2VR_WITH_REPLAYS
    HisPulls(recorded::kPulls, 1);
    HisPulls(recorded::kBack, 0);
    HisSqueezes();
#endif
    HowLongAFingerWaits();
    AHalfClosedHand();
    TheLeftHandRests();
    AnAnswerAfterTheHandHasOpened();
    BesideAGun();
    WithAGunInTheHand();
    OneTapPutsItAway();
    TheClimbItself();
    TheReply();
    TheGunInTheReply();
    return failures ? 1 : 0;
}
