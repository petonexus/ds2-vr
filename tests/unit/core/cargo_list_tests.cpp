// The list of the cargo behind the back: what opens it, what takes a piece, what closes it, and everything near it that may not.
#include "core/cargo_list.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <optional>

#include "core/hand_grab.h"

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "cargo list: %s\n", why);
    std::exit(1);
}

using Step = core::CargoListHand::Step;

struct Player {
    unsigned ms;
    std::uint64_t now = 1000;
    core::Pose head{{}, {0, 1.6f, 0}};
    core::ListHand hand;
    core::CargoListHand list;
    bool allowed = true;
    int opens = 0, takes = 0, closes = 0;

    explicit Player(unsigned frame) : ms(frame) {
        hand.tracked = hand.free = true;
        At(.25f, -.5f, .3f);
        For(200);
    }
    void At(float out, float up, float ahead) { hand.at = head.position + core::Vec3{out, up, -ahead}; }
    void For(unsigned total) {
        for (unsigned t = 0; t < total; t += ms) {
            now += ms;
            const auto step = list.Follow(now, head, hand, allowed);
            opens += step == Step::Opens, takes += step == Step::Takes, closes += step == Step::Closes;
        }
    }
    // Low behind the middle of the back, as measured in his play.
    void Behind() { At(-.05f, -.55f, -.22f); }
    void Open() {
        Behind();
        For(500);
        Check(list.open(), "an open hand that rests low behind the back opens it");
    }
};

void Opens(unsigned ms) {
    Player p(ms);
    p.Behind();
    p.For(270);
    Check(!p.list.open(), "not before 0.3 s");
    p.For(150);
    Check(p.list.open() && p.opens == 1, "but then, and once");
    p.For(2000);
    Check(p.list.open() && p.opens == 1 && !p.closes, "and it stays for as long as the hand does");
    p.At(.1f, -.5f, .2f);
    p.For(100);
    Check(!p.list.open() && p.closes == 1 && !p.takes, "a hand in front closes it and takes nothing");
    p.Open();
    Check(p.opens == 2, "and it can be opened again");
}

// The measured edges of the place: 20 cm behind, 14 cm to the right, 33 to 80 cm down.
void Place(unsigned ms) {
    struct Case {
        float out, up, ahead;
        bool opens;
        const char* why;
    };
    for (const auto& c : {Case{.13f, -.5f, -.25f, true, "13 cm to the right is behind his back"},
                          Case{.20f, -.5f, -.25f, false, "20 cm to the right is beside him, where the hand hangs"},
                          Case{0, -.34f, -.25f, true, "34 cm down"}, Case{0, -.28f, -.25f, false, "28 cm down is the shoulder blade"},
                          Case{0, -.79f, -.25f, true, "79 cm down"}, Case{0, -.85f, -.25f, false, "85 cm down is below the back"},
                          Case{0, -.5f, -.21f, true, "21 cm behind"},
                          Case{-.18f, -.55f, -.18f, false, "18 cm behind is the thigh of one who bends forward"}}) {
        Player p(ms);
        p.At(c.out, c.up, c.ahead);
        p.For(1000);
        Check(p.list.open() == c.opens, c.why);
    }
}

// The right side of the back opens it for a hand whose fingers point back, as his did when he reached there on 25 December 2026.
void Side(unsigned ms) {
    struct Case {
        float out, up, ahead, back;  // `back` in degrees from straight down
        bool opens;
        const char* why;
    };
    for (const auto& c : {Case{.20f, -.50f, -.25f, 25, true, "20 cm to the right, the fingers back"},
                          Case{.36f, -.62f, -.22f, 25, true, "36 cm, as far as he reached"},
                          Case{.20f, -.50f, -.25f, 5, false, "a hand that hangs there as he walks"},
                          Case{.20f, -.50f, -.25f, -30, false, "or that swings with its fingers ahead"},
                          Case{.46f, -.62f, -.25f, 25, false, "46 cm is out beside him"},
                          Case{.25f, -.55f, -.12f, 25, false, "12 cm behind is the holster"},
                          Case{.20f, -.28f, -.25f, 25, false, "28 cm down is the shoulder blade"},
                          Case{-.05f, -.55f, -.22f, -30, true, "behind the middle the fingers do not matter"}}) {
        Player p(ms);
        const float turn = c.back * std::numbers::pi_v<float> / 180;
        p.hand.fingers = core::Vec3{0, -std::cos(turn), std::sin(turn)};
        p.At(c.out, c.up, c.ahead);
        p.For(1000);
        Check(p.list.open() == c.opens, c.why);
    }
    Player p(ms);
    p.At(.20f, -.50f, -.25f);
    p.For(1000);
    Check(!p.opens, "and without the fingers, as with the place turned off, the side opens nothing");
}

// The shorter reach ends between the holster and the old 20 cm limit. The wrist turns back on the way there.
void ReachBack(Player& p, float end = -.17f, float out = .28f, float up = -.53f) {
    for (unsigned t = 0; t < 300; t += p.ms) {
        const float part = static_cast<float>(t) / 300;
        p.At(out, up, .10f + (end - .10f) * part);
        p.For(p.ms);
    }
    p.At(out, up, end);
}

void ShortReach(unsigned ms) {
    constexpr core::Vec3 back{0, -.8660254f, .5f};
    for (float out : {.14f, .28f, .36f}) {
        Player p(ms);
        p.hand.fingers = back;
        ReachBack(p, -.17f, out);
        p.For(120);
        Check(!p.opens, "swinging through the short reach is not enough");
        p.For(150);
        Check(p.opens == 1 && p.list.open(), "a short open reach and pause open the list");
        p.For(800);
        p.hand.grip = 1;
        p.For(100);
        Check(p.opens == 1 && p.takes == 1, "a grip still takes once");
        p.hand.grip = 0;
        p.At(.24f, -.5f, .1f);
        p.For(100);
        Check(p.closes == 1, "bringing the hand forward still closes the list");
    }
    Player jump(ms);
    jump.hand.fingers = back;
    jump.At(.28f, -.53f, -.17f);
    jump.For(1000);
    Check(!jump.opens, "a position without the path is not a reach");
    Player holster(ms);
    holster.hand.fingers = back;
    ReachBack(holster, -.13f);
    holster.For(500);
    holster.hand.grip = 1;
    holster.For(200);
    Check(!holster.opens && !holster.takes, "the holster still belongs to the draw");

    enum Block { Swing, Stow, Squeeze, Trigger, Lost, Menu };
    for (auto skip : {Swing, Stow, Squeeze, Trigger, Lost, Menu}) {
        Player p(ms);
        p.hand.fingers = back;
        if (skip == Swing) p.hand.fingers = core::Vec3{0, -1, 0};
        if (skip == Stow) p.hand.free = false;
        if (skip == Squeeze) p.hand.grip = 1;
        if (skip == Trigger) p.hand.index = 1;
        if (skip == Lost) p.hand.tracked = false;
        if (skip == Menu) p.allowed = false;
        ReachBack(p);
        p.hand.free = p.hand.tracked = p.allowed = true;
        p.hand.grip = p.hand.index = 0;
        p.hand.fingers = back;
        p.For(800);
        Check(!p.opens, "no short reach after a swing, stow, squeeze, trigger, lost tracking or menu");
    }
    Player bend(ms);
    bend.hand.fingers = back;
    bend.At(.28f, -.53f, .1f);
    for (unsigned t = 0; t < 300; t += ms) {
        bend.head.position.z = -.27f * static_cast<float>(t) / 300;
        bend.For(ms);
    }
    bend.head.position.z = -.27f;
    bend.For(500);
    Check(!bend.opens, "leaning forward past a stationary hand is not a reach");
    struct SwingPath {
        float period, radius, middle;
        float Ahead(unsigned t) const { return middle + radius * std::cos(static_cast<float>(t) * 2 * std::numbers::pi_v<float> / period); }
    };
    for (const auto arc : {SwingPath{1000, .18f, 0}, SwingPath{1600, .18f, 0}, SwingPath{2000, .18f, 0},
                           SwingPath{1800, .10f, -.07f}, SwingPath{2500, .18f, 0}}) {
        Player walk(ms);
        walk.hand.fingers = back;
        for (unsigned t = 0; t < 8000; t += ms) {
            walk.At(.28f, -.65f, arc.Ahead(t));
            walk.For(ms);
        }
        Check(!walk.opens, "even fingers angled back during a slow walking swing do not open the list");
    }
    // The same path can be intentional. Stop at its back instead of swinging forward.
    for (const auto arc : {SwingPath{1800, .10f, -.07f}, SwingPath{2500, .18f, 0}, SwingPath{3000, .18f, 0}}) {
        Player rest(ms);
        rest.hand.fingers = back;
        for (unsigned t = 0; t < arc.period / 2; t += ms) {
            rest.At(.28f, -.65f, arc.Ahead(t));
            rest.For(ms);
        }
        rest.At(.28f, -.65f, arc.middle - arc.radius);
        rest.For(270);
        Check(rest.opens == 1 && rest.list.open(), "a slow reach that stops behind the waist still opens the list");
    }
    Player sway(ms);
    sway.hand.fingers = back;
    ReachBack(sway);
    const SwingPath small{410, .005f, -.17f};
    for (unsigned t = 0; t < 270; t += ms) {
        sway.At(.28f, -.53f, small.Ahead(t));
        sway.For(ms);
    }
    Check(sway.opens == 1, "the hand can still move a few millimetres as it rests");
}

void NotOpened(unsigned ms) {
    const auto stays_shut = [&](const char* why, auto change) {
        Player p(ms);
        change(p);
        p.For(800);
        Check(!p.opens, why);
    };
    stays_shut("a closed hand", [](Player& p) { p.Behind(), p.hand.grip = 1; });
    stays_shut("a finger on the trigger", [](Player& p) { p.Behind(), p.hand.index = 1; });
    stays_shut("a hand with something in it", [](Player& p) { p.Behind(), p.hand.free = false; });
    stays_shut("a menu", [](Player& p) { p.Behind(), p.allowed = false; });
    stays_shut("a hand that the cameras lost long ago", [](Player& p) {
        p.hand.tracked = false;
        p.For(1500);
        p.Behind();
    });
    // He puts a piece away low on the back and the hand is empty there.
    stays_shut("a hand that has just let a piece go there", [](Player& p) {
        p.hand.free = false, p.hand.grip = 1;
        p.Behind();
        p.For(500);
        p.hand.free = true, p.hand.grip = 0;
    });
    // An arm that swings as he walks, 60 cm a second.
    Player p(ms);
    for (float way = .06f; p.now < 6000; way = -way) for (unsigned t = 0; t < 200; t += ms) {
        const auto at = *p.hand.at - p.head.position;
        p.At(0, std::clamp(at.y + way * static_cast<float>(ms) / 100, -.75f, -.4f), -.25f);
        p.For(ms);
    }
    Check(!p.opens, "a hand that does not rest");
}

void Takes(unsigned ms) {
    Player p(ms);
    p.Open();
    p.hand.grip = 1;
    p.For(1000);
    Check(p.takes == 1 && p.list.open(), "one closing asks once, and a piece that does not fit leaves the list open");
    p.hand.grip = 0;
    p.For(200);
    p.hand.grip = 1;
    p.For(ms);
    Check(p.takes == 2, "a new closing asks again");
    p.list.Took();
    p.hand.free = false;
    p.For(500);
    Check(!p.list.open(), "a piece in the hand ends it");
    p.hand.free = true, p.hand.grip = 0;
    p.For(1000);
    Check(p.opens == 1, "a piece let go there opens nothing");
    p.At(.2f, -.5f, .3f);
    p.For(100);
    p.Open();
    Check(p.opens == 2, "until the hand has been in front");
}

void OutOfSight(unsigned ms) {
    Player p(ms);
    p.Behind();
    p.hand.tracked = false;
    p.For(500);
    Check(p.list.open(), "the last place that is known opens it, for a second");
    p.At(0, -.5f, .4f);  // the place drifts
    p.For(3000);
    Check(p.list.open() && !p.closes, "a hand that nobody sees does not close it");
    p.hand.grip = 1;
    p.For(500);
    Check(!p.takes, "nor take: the game gives nothing to a hand that is lost");
    p.hand.tracked = true;
    p.For(ms);
    Check(p.takes == 1 && !p.closes, "it takes as it comes into sight, still closed, wherever that is");
    Player q(ms);
    q.Open();
    q.hand.tracked = false, q.hand.grip = 1;
    q.For(300);
    q.hand.grip = 0;
    q.For(300);
    q.hand.tracked = true;
    q.For(300);
    Check(!q.takes && q.list.open(), "a hand that opened again out of sight has changed its mind");
}

// What is there already goes on as it was.
void Neighbours(unsigned ms) {
    // The quick grab at the shoulder blade, at the only heights that both places have: he closes on arrival.
    Player p(ms);
    const core::Vec3 shoulder = p.head.position + core::Vec3{.17f, -.22f, .05f};
    p.At(.10f, -.35f, -.25f);
    Check(core::AtBackpackShoulder(*p.hand.at, shoulder, {0, 0, -1}, {0, 1, 0}), "this is where a quick grab closes too");
    p.For(150);
    p.hand.grip = 1;
    p.For(500);
    Check(!p.opens && !p.takes, "a quick grab opens no list");
    // The holster: the open hand goes there, rests and closes.
    Player q(ms);
    q.At(.28f, -.70f, 0);
    Check(core::HipDraw::AtHip(q.head, *q.hand.at), "this is the holster");
    q.For(1000);
    Check(!q.opens, "a hand that rests at the holster opens no list");
    q.Open();
    q.At(.28f, -.70f, -.10f);
    Check(core::HipDraw::AtHip(q.head, *q.hand.at), "its back part");
    q.For(ms);
    Check(!q.list.open() && q.closes == 1, "and one that goes there from the list closes it, so the grip draws");
    Player draw(ms);
    draw.Open();
    draw.At(.28f, -.70f, -.15f);
    draw.For(100);
    draw.At(.28f, -.70f, -.13f);
    draw.hand.grip = .8f;
    draw.For(ms);
    Check(!draw.takes && draw.closes == 1, "a fresh grip at the holster must not take a piece from the list");
    // Something else takes the hands, and the view, while it is open.
    Player r(ms);
    r.Open();
    r.allowed = false;
    r.For(ms);
    Check(!r.list.open() && r.closes == 1, "a menu closes it");
    r.allowed = true;
    r.For(1000);
    Check(r.opens == 1, "and it does not come back with the hand still there");
    // He looks to the side and down at the list. Straight down nobody can say where the front is.
    Player s(ms);
    s.Open();
    s.head.orientation = {0, std::sin(std::numbers::pi_v<float> / 12), 0, std::cos(std::numbers::pi_v<float> / 12)};
    s.For(500);
    s.head.orientation = {-std::sin(std::numbers::pi_v<float> / 4), 0, 0, std::cos(std::numbers::pi_v<float> / 4)};
    s.For(500);
    Check(s.list.open(), "a look to the side or down leaves it open");
}

void Stick() {
    core::ListStick stick;
    std::uint64_t now = 1000;
    const auto hold = [&](float x, float y, bool open, unsigned ms) {
        int rows = 0;
        for (unsigned t = 0; t < ms; t += 11) rows += stick.Follow(now += 11, x, y, open, true);
        return rows;
    };
    Check(!hold(0, -1, false, 500) && !stick.owns(), "without the list the stick is the game's");
    Check(!hold(0, -1, true, 1000) && stick.owns(), "a push from before goes nowhere, and turns nobody");
    hold(0, 0, true, 50);
    Check(hold(0, -1, true, 200) == 1, "down is the next row, once");
    hold(0, 0, true, 50);
    Check(hold(0, 1, true, 200) == -1, "up is the one before");
    hold(0, 0, true, 50);
    Check(!hold(1, .2f, true, 1000), "a push to the side is nothing");
    hold(0, 0, true, 50);
    const int rows = hold(0, -1, true, 1000);
    Check(rows >= 4 && rows <= 5, "held, it goes on");
    Check(!hold(0, -1, false, 500) && stick.owns(), "it stays the list's until it is let go");
    hold(0, 0, false, 11);
    Check(!stick.owns(), "and is the game's again");

    Check(core::ListRow(0, -1, 5) == 0 && core::ListRow(4, 1, 5) == 4 && core::ListRow(1, 1, 5) == 2, "it stops at both ends");
    Check(core::ListRow(9, 0, 3) == 2 && core::ListRow(3, 1, 0) == 0, "and follows a list that has become shorter");
}

void InterruptedStick() {
    struct Sample { float x, y; bool available; };
    for (const auto lost : {Sample{0, 0, false}, Sample{0, -1, false}, Sample{std::numeric_limits<float>::quiet_NaN(), 0, true},
                            Sample{0, std::numeric_limits<float>::infinity(), true}}) {
        core::ListStick stick;
        Check(!stick.Follow(90, lost.x, lost.y, false, lost.available) && !stick.owns(), "a closed list takes no stick");
        stick.Follow(100, 0, 0, true, true);
        Check(stick.Follow(110, 0, -1, true, true) == 1, "the right stick goes down one row");
        Check(!stick.Follow(120, lost.x, lost.y, false, lost.available) && stick.owns(), "a lost stick is not centred");
        Check(!stick.Follow(130, 0, -1, false, true) && stick.owns(), "the last direction cannot become a crouch on return");
        Check(!stick.Follow(140, .2f, 0, false, true) && !stick.owns(), "a valid resting stick goes back to the world");
        stick.Follow(200, 0, 0, true, true);
        Check(!stick.Follow(210, lost.x, lost.y, true, lost.available) && !stick.Follow(220, 0, -1, true, true),
              "a lost direction cannot move the selection on recovery");
        stick.Follow(230, 0, 0, true, true);
        Check(stick.Follow(240, 0, -1, true, true) == 1, "a fresh push still selects the next row");
    }
}

}  // namespace

int main() {
    for (const unsigned ms : {8u, 11u, 33u}) {
        Opens(ms);
        Place(ms);
        Side(ms);
        ShortReach(ms);
        NotOpened(ms);
        Takes(ms);
        OutOfSight(ms);
        Neighbours(ms);
    }
    Stick();
    InterruptedStick();
    return 0;
}
