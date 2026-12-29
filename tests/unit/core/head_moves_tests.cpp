// The body in place of a button: a hop out of bent knees, a quick move to one side, and a lean against a fall.
#include "core/head_moves.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "head moves: %s\n", why);
    std::exit(1);
}

// A player who looks along -Z, `turn` radians to the left of it. The head turns about the neck.
struct Player {
    unsigned ms = 11;
    std::uint64_t now = 1000;
    float x = 0, y = 1.6f, z = 0, turn = 0;
    core::NeckPath path;

    core::Pose Head() const {
        const core::Quat q{0, std::sin(turn / 2), 0, std::cos(turn / 2)};
        return {q, core::Vec3{x, y, z} + core::Rotate(q, {0, 0, -.10f})};
    }
    std::optional<core::FloorAxes> Axes() const { return core::FloorAxesOf(Head()); }
    core::Vec3 Neck() const { return core::NeckUnder(Head(), *Axes()); }
    void Tick() {
        now += ms;
        path.Add(now, Neck());
    }
    // Takes `value` to `to` in `total` milliseconds and calls `each` for every frame.
    template <class Each>
    void Move(float& value, float to, unsigned total, Each each) {
        const float from = value;
        const auto began = now;
        do {
            const float part = std::min(1.f, static_cast<float>(now + ms - began) / static_cast<float>(total));
            value = from + (to - from) * part;
            Tick();
            each();
        } while (now - began < total);
    }
};

void Neck() {
    Player p;
    const auto before = p.Neck();
    p.turn = 1;
    Check(core::Length(p.Neck() - before) < .001f, "a turn of the head leaves the neck where it is");
    p.turn = 0;
    const auto axes = p.Axes();
    Check(axes && core::Length(axes->forward - core::Vec3{0, 0, -1}) < .001f && core::Length(axes->right - core::Vec3{1, 0, 0}) < .001f,
          "ahead is -Z and right is +X");
    const core::Pose down{{-std::sin(.75f), 0, 0, std::cos(.75f)}, {0, 1.6f, 0}};
    Check(!core::FloorAxesOf(down), "a face straight to the floor has no way ahead");
}

// Knees that bend by `dip`, and arms that go from the belt to over the eyes while the player comes up.
int Hops(unsigned ms, float dip, bool arms, unsigned dip_ms = 250, bool free = true, float high = .12f) {
    Player p;
    p.ms = ms;
    core::KneeHop hop;
    float hand = -.7f;
    int presses = 0;
    bool held = false;
    const auto each = [&] {
        const auto head = p.Head().position;
        const std::array<std::optional<core::Vec3>, 2> hands{core::Vec3{-.24f, head.y + hand, -.2f}, core::Vec3{.24f, head.y + hand, -.2f}};
        const bool down = hop.Follow(p.now, head, p.path, hands, free);
        presses += down && !held;
        held = down;
    };
    p.Move(p.x, 0, 800, each);
    p.Move(p.y, 1.6f - dip, dip_ms, each);
    const float up_from = p.y;
    const auto began = p.now;
    p.Move(p.y, 1.62f, 220, [&] {
        if (arms) hand = -.7f + std::min(1.f, static_cast<float>(p.now - began) / 220) * (high + .7f);
        each();
    });
    Check(p.y > up_from, "he stands again");
    p.Move(p.x, 0, 900, each);
    return presses;
}

void Hop() {
    for (const unsigned ms : {8u, 11u, 16u, 33u}) {
        Check(Hops(ms, .12f, true) == 1, "bent knees and both arms up are one hop");
        Check(Hops(ms, .02f, true) == 0, "arms that go up to the headset without the knees are none");
        Check(Hops(ms, 0, true, 250, true, .3f) == 1, "thrown well over the head they need no knees");
        Check(Hops(ms, .12f, false) == 0, "nor are knees without the arms");
        Check(Hops(ms, .45f, true) == 1, "deep knees and both arms up are one hop too");
        Check(Hops(ms, .45f, false) == 0, "but not somebody who only gets up from a crouch");
        Check(Hops(ms, .12f, true, 250, false) == 0, "nor hands that have something else to do");
    }
}

#ifdef DS2VR_WITH_REPLAYS
struct Pose { unsigned at; float eyes, left, right; };
template <std::size_t N>
std::pair<int, unsigned> HisJump(const Pose (&poses)[N], unsigned up, bool arms = true) {
    core::KneeHop hop;
    core::NeckPath path;
    int presses = 0;
    unsigned first = 0;
    bool held = false;
    for (unsigned t = 0; t <= poses[N - 1].at + 1500; t += 42) {
        std::size_t i = 0;
        while (i + 2 < N && poses[i + 1].at <= t) ++i;
        const auto &a = poses[i], &b = poses[i + 1];
        const float part = std::clamp((static_cast<float>(t) - static_cast<float>(a.at)) / static_cast<float>(b.at - a.at), 0.f, 1.f);
        const auto mix = [&](float from, float to) { return from + (to - from) * part; };
        const core::Vec3 head{0, mix(a.eyes, b.eyes), 0};
        const float left = arms ? mix(a.left, b.left) : -.60f, right = arms ? mix(a.right, b.right) : -.60f;
        const std::uint64_t now = 1000 + t;
        path.Add(now, head);
        const bool down = hop.Follow(now, head, path, {core::Vec3{-.2f, head.y + left, -.2f}, core::Vec3{.2f, head.y + right, -.2f}}, true, t < up);
        if (down && !held && !presses++) first = t;
        held = down;
    }
    return {presses, first};
}

void HisJumps() {
#include "recorded_jumps.inl"
    const auto check = [](const auto& poses, unsigned up) {
        const auto [presses, first] = HisJump(poses, up);
        Check(presses == 1 && first >= up && first <= up + 42, "his deep standing jump is one jump, as soon as the game is out of the crouch");
        Check(!HisJump(poses, up, false).first, "getting up in the same way with quiet hands is none");
        Check(!HisJump(poses, 100000).first, "and a crouch that the game keeps is not jumped out of");
    };
    check(a, 1870);
    check(b, 2290);
    check(c, 3560);
}
#endif

struct Dodger {
    Player p;
    core::SideStep step;
    bool guards = true;
    int steps = 0, way = 0;
    std::uint64_t stick_at = 0, button_at = 0, button_off = 0, stick_off = 0;

    void Each() {
        const bool before = step.Stick(p.now - p.ms).has_value(), pressed = step.Presses(p.now - p.ms);
        step.Follow(p.now, p.path, p.Axes(), guards);
        const auto stick = step.Stick(p.now);
        if (stick && !before) ++steps, way = *stick, stick_at = p.now;
        if (step.Presses(p.now) && !pressed) button_at = p.now;
        if (step.Presses(p.now)) button_off = p.now;
        if (stick) stick_off = p.now;
    }
    void Go(float to, unsigned total) { p.Move(p.x, to, total, [this] { Each(); }); }
};

void Step() {
    for (const unsigned ms : {8u, 11u, 16u, 33u}) {
        for (const int side : {-1, 1}) {
            Dodger d;
            d.p.ms = ms;
            d.Go(0, 600);
            d.Go(.25f * static_cast<float>(side), 220);
            Check(d.steps == 1 && d.way == side, "a quick move to one side is a dodge to that side");
            d.Go(0, 300);
            d.Go(0, 400);
            Check(d.steps == 1, "and the way back is none");
            Check(d.stick_at < d.button_at && d.button_off < d.stick_off, "the stick is there before the button and after it");
            d.Go(0, 1000);
            d.Go(.25f * static_cast<float>(side), 220);
            Check(d.steps == 2, "the next one counts again");
        }
        Dodger slow;
        slow.p.ms = ms;
        slow.Go(0, 600);
        slow.Go(.30f, 1350);  // 8 cm in 0.36 s, the most that he swayed with the fists up. His own dodges begin at 9 cm.
        Check(!slow.steps, "a slow sway is none");
        // His own, with the fists up: 10 cm to the left in a third of a second, a rest, 22 cm to the right and 20 cm back.
        Dodger his;
        his.p.ms = ms;
        his.Go(0, 1000);
        his.Go(-.10f, 330);
        Check(his.steps == 1 && his.way == -1, "his first dodge, by 10 cm");
        his.Go(-.12f, 200);
        his.Go(-.12f, 200);
        his.Go(.12f, 420);
        Check(his.steps == 2 && his.way == 1, "his second, straight on to the other side");
        his.Go(.14f, 300);
        his.Go(.14f, 100);
        his.Go(-.11f, 550);
        Check(his.steps == 3 && his.way == -1, "and his third");
        // What his body did after a blow (voice 1497 s): 7 cm in the same time, on and on.
        Dodger sways;
        sways.p.ms = ms;
        sways.Go(0, 600);
        sways.Go(.15f, 760);
        Check(!sways.steps, "his sway with the fists up is none");
        Dodger recoils;
        recoils.p.ms = ms;
        recoils.guards = false;
        recoils.Go(0, 600);
        recoils.Go(.10f, 330);
        recoils.guards = true;
        recoils.Go(.14f, 140);
        recoils.Go(.14f, 600);
        Check(!recoils.steps, "nor is the way back from a blow, before the fists were up");
        Dodger open;
        open.p.ms = ms;
        open.guards = false;
        open.Go(0, 600);
        open.Go(.25f, 220);
        Check(!open.steps, "nor is anything without the guard");
        Dodger ahead;
        ahead.p.ms = ms;
        ahead.Go(0, 600);
        ahead.p.Move(ahead.p.z, -.30f, 220, [&] { ahead.Each(); });
        Check(!ahead.steps, "nor a step ahead");
        Dodger looks;
        looks.p.ms = ms;
        looks.Go(0, 600);
        looks.p.Move(looks.p.turn, 1.2f, 220, [&] { looks.Each(); });
        Check(!looks.steps, "nor a look over the shoulder");
    }
}

void Lean() {
    for (const std::size_t strap : {std::size_t{0}, std::size_t{1}}) {
        const float side = strap ? 1.f : -1.f;
        Player p;
        p.x = .05f;  // he always stands a little askew
        core::BalanceLean lean;
        std::optional<std::size_t> asked, pulls;
        const auto each = [&] { pulls = lean.Follow(p.now, p.Neck(), p.Axes(), asked); };
        p.Move(p.x, .05f, 3000, each);
        p.Move(p.x, .05f + .12f * side, 300, each);
        Check(!pulls, "a lean that the game did not ask for pulls nothing");
        p.Move(p.x, .05f, 300, each);
        p.Move(p.x, .05f, 3000, each);
        asked = strap;
        p.Move(p.x, .05f, 300, each);
        Check(!pulls, "nor does standing as ever");
        p.Move(p.x, .05f - .12f * side, 300, each);
        Check(!pulls, "nor a lean with the fall");
        p.Move(p.x, .05f + .12f * side, 400, each);
        Check(pulls == strap, "a lean to the strap's side pulls it");
        asked.reset();
        p.Move(p.x, p.x, 200, each);
        Check(pulls == strap, "also for a moment after the game stops asking");
        p.Move(p.x, p.x, 500, each);
        Check(!pulls, "and no longer");
    }
}

}  // namespace

int main() {
    Neck();
    Hop();
#ifdef DS2VR_WITH_REPLAYS
    HisJumps();
#endif
    Step();
    Lean();
    std::puts("head moves: ok");
}
