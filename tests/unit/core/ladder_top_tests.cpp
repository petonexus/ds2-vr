// The last bar of a ladder with rock before it: when both hands ask for the jump, and when they do not.
#include "core/ladder_top.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ladder top: %s\n", why);
    std::exit(1);
}

core::Quat Turned(float degrees) {
    const float half = degrees * 3.14159265f / 360;
    return {0, std::sin(half), 0, std::cos(half)};
}

struct Player {
    core::LadderTop top;
    core::GripSample hands;
    core::Pose head{{0, 0, 0, 1}, {}};
    core::LadderSpot spot{{0, -8, -.4f}, {1, 0, 0}, {0, 1, 0}, .233f, .1f, 9.7f, 7.4f};
    std::uint64_t now = 1000;
    int jumps = 0;
    bool rock = true;  // the game says no as soon as it is asked

    Player() {
        for (std::size_t side = 0; side < 2; ++side) {
            hands.grips[side] = core::Pose{{}, {side ? .15f : -.15f, -.15f, -.4f}};
            hands.curls[side] = {0, 0};
        }
        Wait(100);
    }
    void Step() {
        now += 11;
        jumps += top.Step(now, hands, head, spot, rock && top.Asks(now));
    }
    void Wait(int ms) { for (int at = 0; at < ms; at += 11) Step(); }
    void Close(std::size_t side, bool closed = true) { hands.curls[side].grip = closed ? 1.f : 0.f; Wait(50); }
    void Both(bool closed = true) { Close(0, closed), Close(1, closed); }
    void Move(float left, float right, int ms = 300) {
        for (int at = 0; at < ms; at += 11) {
            hands.grips[0]->position.y += left * 11 / static_cast<float>(ms);
            hands.grips[1]->position.y += right * 11 / static_cast<float>(ms);
            Step();
        }
    }
};

}  // namespace

int main() {
    Player p;
    p.Both();
    p.Wait(3000);
    p.Move(-.10f, -.10f);
    Check(!p.jumps && !p.top.Asks(p.now), "hands that hold the last bar, and settle there, ask for nothing");
    p.Move(-.10f, -.10f);
    Check(p.jumps == 1, "both down by 15 cm is one jump, once the game has said no");
    Player again;
    again.Both();
    again.Move(-.3f, -.3f);
    Check(again.jumps == 1 && again.top.Going(again.now), "one jump");
    again.Wait(700);
    again.Move(.3f, .3f);
    again.Move(-.3f, -.3f);
    Check(again.jumps == 1 && !again.top.Going(again.now), "the same fists give no second one");
    again.Both(false);
    again.Move(.3f, .3f);
    again.Both();
    again.Move(-.3f, -.3f);
    Check(again.jumps == 2, "hands that have opened do");

    // From the button to the air, and back onto the ladder as in his session.
    Player air;
    air.Both();
    while (!air.jumps) air.Move(-.02f, -.02f, 22);
    Check(air.top.Presses(air.now) && !air.top.Presses(air.now + 200) && air.top.Going(air.now + 200) && !air.top.Going(air.now + 700),
          "a short press, and the stick for as long as he is in the air");
    air.top.Leave();
    const auto way = air.top.Way(air.head);
    Check(way && way->ahead > .99f && std::abs(way->across) < .01f, "the stick goes at the ladder");
    const auto aside = air.top.Way({Turned(30), {}});  // he looks 30 degrees to the left, so the ladder is to his right
    Check(aside && std::abs(aside->ahead - .866f) < .01f && std::abs(aside->across - .5f) < .01f, "also while he looks aside");
    air.now += 100;
    air.Step();
    Check(!air.top.Going(air.now), "on the ladder again it is over");

    for (const std::size_t side : {0u, 1u}) {
        Player one;
        one.Close(side);
        one.Move(-.4f, -.4f);
        Check(!one.jumps && !one.top.Asks(one.now), "one closed hand climbs");
        Player still;
        still.Both();
        still.Move(side ? 0 : -.4f, side ? -.4f : 0);
        Check(!still.jumps && !still.top.Asks(still.now), "nor does one that pulls while the other holds on");
    }
    Player free;
    free.rock = false;
    free.Both();
    free.Move(-.3f, -.3f);
    Check(free.top.Asks(free.now) && !free.jumps, "the game is asked first");
    free.Wait(1000);
    Check(!free.top.Asks(free.now) && !free.jumps, "and where it does not say no, nothing jumps");
    Player lower;
    lower.spot.body = 6.5f;
    lower.Both();
    lower.Move(-.4f, -.4f);
    Check(!lower.jumps && !lower.top.Asks(lower.now), "farther down a pull is a step");
    // The last review of 26 December 2026: one hand down below the last bars, the other 1.2 s later, and then the body comes over the line.
    for (const bool mirrored : {false, true}) {
        Player old;
        old.spot.body = 6.85f;
        old.Both();
        const auto down = [&](bool first) { first != mirrored ? old.Move(-.16f, 0, 100) : old.Move(0, -.16f, 100); };
        down(true);
        old.Wait(1100);
        down(false);
        old.spot.body = 7.05f;
        old.Wait(1000);
        Check(!old.jumps && !old.top.Asks(old.now), "two old pulls from farther down are not one at the last bars");
        old.Move(-.2f, -.2f);
        Check(old.jumps == 1, "and both together there jump at once");
    }
    Player across;
    across.spot.body = 6.85f;
    across.Both();
    across.Move(-.2f, -.2f, 200);
    across.spot.body = 7.05f;
    across.Wait(50);
    Check(across.jumps == 1, "one pull of both that takes him over the line counts");
    Player away;
    away.head.orientation = Turned(80);
    away.Both();
    away.Move(-.4f, -.4f);
    Check(!away.jumps, "nobody jumps past the rock that he does not look at");
    Player closed;
    closed.top.Interrupt();
    closed.hands.curls[0].grip = closed.hands.curls[1].grip = 1;
    closed.Move(-.4f, -.4f);
    Check(!closed.jumps, "fists that were closed before he came there open first");
    Player squat;
    squat.Both();
    for (int i = 0; i < 40; ++i) {
        squat.head.position.y -= .01f;
        for (auto& grip : squat.hands.grips) grip->position.y -= .01f;
        squat.Step();
    }
    Check(!squat.jumps, "bending the knees pulls nothing");
    Player lost;
    lost.Both();
    lost.hands.paused = 2;
    lost.Move(-.4f, -.4f);
    Check(!lost.jumps, "a hand that the cameras do not see pulls nothing");
    lost.hands.paused = 0;
    lost.Wait(200);
    Check(!lost.jumps && !lost.top.Asks(lost.now), "nor does the way that it made out of sight");
    lost.Move(-.2f, -.2f);
    Check(lost.jumps == 1, "from where it came back a pull is a pull");

    for (const std::size_t side : {0u, 1u}) {
        Player apart;  // 23:01 of his recording: a step with one hand, and 1.4 s later one with the other, both closed
        apart.Both();
        apart.Move(side ? 0 : -.16f, side ? -.16f : 0);
        apart.Wait(1100);
        apart.Move(side ? -.16f : 0, side ? 0 : -.16f);
        apart.Wait(1000);
        Check(!apart.jumps && !apart.top.Asks(apart.now), "two pulls, one after the other, are not one");
        apart.Move(-.2f, -.2f);
        Check(apart.jumps == 1, "both together are, from where they are by then");
        Player gone;
        gone.Both();
        gone.Move(side ? 0 : -.16f, side ? -.16f : 0, 200);
        gone.hands.paused = side ? 2 : 1;
        gone.Move(side ? -.16f : 0, side ? 0 : -.16f, 200);
        gone.Wait(1000);
        Check(!gone.jumps && !gone.top.Asks(gone.now), "a hand that was down before the cameras lost it is no half of a pull");
        Player uneven;
        uneven.Both();
        uneven.Move(side ? 0 : -.05f, side ? -.05f : 0, 100);
        uneven.Move(-.2f, -.2f);
        Check(uneven.jumps == 1, "hands that are a little apart pull together");
    }
    for (const std::size_t side : {0u, 1u}) {
        for (const unsigned gap : {400u, 401u, 430u}) {  // with a sample only every 200 ms or so
            Player late;
            late.Both();
            const auto at = [&](std::uint64_t when) { late.now = when - 11, late.Step(); };
            late.hands.grips[side]->position.y -= .16f;
            late.Step();
            const auto first = late.now;
            at(first + 200);
            late.hands.grips[1 - side]->position.y -= .16f;
            at(first + gap);
            Check(late.top.Asks(late.now) == (gap <= core::LadderTop::kTogetherMs), "the other hand has .4 s and not one sample more");
        }
    }
    Player blind;
    blind.rock = false;
    blind.Both();
    blind.Move(-.3f, -.3f);
    Check(blind.top.Asks(blind.now), "the game is asked");
    blind.hands.paused = 1;
    blind.rock = true;
    blind.Wait(300);
    Check(!blind.top.Asks(blind.now) && !blind.jumps, "and no more once a hand is out of sight");
    std::puts("ladder top: ok");
}
