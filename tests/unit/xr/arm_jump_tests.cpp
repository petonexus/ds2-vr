// Both arms thrown up during a run, from the controllers to the game's jump button, with the player's own recorded arms.
#include "body_fixture.h"

#include <array>
#include <cmath>
#include <iterator>
#include <vector>

#ifdef DS2VR_WITH_REPLAYS
#include "../core/recorded_gun_jumps.h"
#endif

namespace {

#ifdef DS2VR_WITH_REPLAYS
using his_run::Row;
#endif

struct Rig {
    Game game;
    std::string fists = R"({"ok": true, "reach": true, "fighting": false, "touches": [0, 0]})";
    xr::BodyFeed body{[this](const std::string& request) { return request.starts_with("fists") ? fists : game.Reply(request); }};
    xr::ControllerFrame hands;
    core::Pose head{{}, {0, 1.6f, 0}};
    std::uint64_t now = 100;
    unsigned ms = 11;
    std::array<core::Vec3, 2> at{{{-.24f, -.7f, 0}, {.24f, -.7f, 0}}};
    std::array<bool, 2> lost{};
    bool runs = true;       // the game's own word
    int jumps = 0, all = 0;  // presses of the jump, and every button and trigger
    unsigned held = 0, longest = 0;

    explicit Rig(const char* uses = R"(, "hands": ["free", "free"], "bare": true)") {
        game.firearm = uses;
        hands.focused = hands.input.left.active = hands.input.right.active = true;
        std::string why;
        Check(body.Begin(now, 600000, why), "start in the world");
        For(400);
    }
    void Step() {
        now += ms;
        for (std::size_t side = 0; side < 2; ++side)
            (side ? hands.pose.right : hands.pose.left).grip = {!lost[side], !lost[side], {head.orientation, head.position + at[side]}};
        auto frame = Frame(now);
        for (std::size_t eye = 0; eye < 2; ++eye) {
            const auto& p = head.position;
            frame.views[eye].pose = {{0, 0, 0, 1}, {p.x + (eye ? .03f : -.03f), p.y, p.z}};
        }
        body.SetRun(core::RunWord{runs, false, false});
        body.Send(frame, hands, true);
        const int buttons = Buttons(game);
        jumps += (buttons & core::kPadA) && !held;
        held = buttons & core::kPadA ? held + ms : 0;
        longest = std::max(longest, held);
        all |= buttons;
    }
    void For(unsigned total) { for (unsigned t = 0; t < total; t += ms) Step(); }
#ifdef DS2VR_WITH_REPLAYS
    // Repeats a recording. Its stick counts only while `thumb` is true.
    template <std::size_t N>
    void Play(const Row (&rows)[N], bool thumb = true, unsigned until = ~0u) {
        std::size_t row = 0;
        for (unsigned t = 0; t < std::min<unsigned>(until, rows[N - 1].ms); t += ms) {
            while (row + 2 < N && rows[row + 1].ms <= static_cast<int>(t)) ++row;
            const auto &from = rows[row], &to = rows[row + 1];
            const float part = std::clamp((static_cast<float>(t) - from.ms) / (to.ms - from.ms), 0.f, 1.f);
            for (std::size_t side = 0; side < 2; ++side) {
                const auto &a = side ? from.right : from.left, &b = side ? to.right : to.left;
                lost[side] = a[0] == 9999 || b[0] == 9999;
                const auto mix = [&](int i) { return (a[i] + (b[i] - a[i]) * part) / 1000; };
                if (!lost[side]) at[side] = {mix(0), mix(1), mix(2)};
            }
            hands.input.left.stick_y = thumb ? from.stick / 100.f : 0;
            Step();
        }
    }
#endif
    // Both hands from one height over the eyes to another, side by side.
    void Raise(float from, float to, unsigned total, bool left = true, bool right = true) {
        for (unsigned t = 0; t <= total; t += ms) {
            const float y = from + (to - from) * static_cast<float>(t) / total;
            if (left) at[0] = {-.24f, y, -.3f};
            if (right) at[1] = {.24f, y, -.3f};
            Step();
        }
    }
    int Jump(unsigned total = 220, float to = .3f) {
        jumps = 0;
        hands.input.left.stick_y = 1;
        at = {{{-.24f, -.7f, .1f}, {.24f, -.7f, .1f}}};
        For(300);
        Raise(-.7f, to, total);
        For(400);
        return jumps;
    }
};

#ifdef DS2VR_WITH_REPLAYS
void HisOwn() {
    for (const unsigned ms : {8u, 11u, 14u, 33u}) {
        Rig rig;
        rig.ms = ms;
        rig.Play(his_run::kJumps);
        Check(rig.jumps == 2, "each of his two throws of the arms is one jump, not " + std::to_string(rig.jumps));
        Check(rig.longest >= 100 && rig.longest <= 160, "with a short press of the button");
        Rig run;
        run.ms = ms;
        run.Play(his_run::kLongRun);
        Check(!run.jumps, "his long run has none");
        run.Play(his_run::kAfterTheRun);
        Check(!run.jumps, "nor have the hands that go to the headset once the thumb has let go");
    }
}

// The three that he made with a gun out. The gun hangs in the hand; the game may say that he runs or that he walks.
void HisOwnWithAGun() {
    const auto jumps = [](auto& rows, unsigned ms, bool runs, void (*change)(Rig&)) {
        Rig rig;
        rig.ms = ms;
        rig.runs = runs;
        rig.game.armed = true;
        change(rig);
        rig.For(300);
        rig.Play(rows);
        rig.For(900);
        return rig.jumps;
    };
    const auto carried = [](Rig&) {};
    for (const unsigned ms : {8u, 11u, 14u, 33u}) {
        for (const bool runs : {false, true}) {
            const auto when = (runs ? " in a run, " : " in a walk, ") + std::to_string(ms) + " ms a frame";
            Check(jumps(his_run::kGunOnTheMove, ms, runs, carried) == 1, "thrown arms jump with a gun in the hand" + when);
            Check(jumps(his_run::kGunOnTheMoveAgain, ms, runs, carried) == 1, "and the second time" + when);
        }
        Check(jumps(his_run::kGunOnTheSpot, ms, false, carried) == 1, "also where he stands");
    }
    for (const auto change : {+[](Rig& rig) { rig.hands.input.right.squeeze = 1; }, +[](Rig& rig) { rig.hands.input.right.trigger = 1; }}) {
        Check(jumps(his_run::kGunOnTheMove, 11, true, change) == 0, "a gun that is aimed or fired stays on the ground");
        Check(jumps(his_run::kGunOnTheSpot, 11, false, change) == 0, "also where he stands");
    }
}
#endif

void OnlyInARun() {
    Rig rig;
    Check(rig.Jump() == 1 && rig.Jump() == 1, "a run and both arms up");
    Check(rig.Jump(300) == 1, "also a little slower");
    Check(rig.Jump(900) == 0, "arms that rise in no hurry are something else");
    rig.runs = false;
    rig.For(1000);
    Check(rig.Jump(220, .12f) == 0, "in a walk, hands that go no higher than the headset are no jump");
    Check(rig.Jump() == 1, "and hands well over the head are one");
    rig.runs = true;
    Check(rig.Jump(220, .12f) == 1, "in a run the forehead is enough");
    rig.jumps = 0;
    rig.at = {{{-.24f, -.7f, .1f}, {.24f, -.7f, .1f}}};
    rig.For(300);
    rig.Raise(-.7f, .3f, 220, true, false);
    rig.For(500);
    rig.Raise(-.7f, .3f, 220, false, true);
    rig.For(500);
    Check(!rig.jumps, "one arm after the other is no jump");
    rig.at = {{{-.24f, -.7f, .1f}, {.24f, -.7f, .1f}}};
    rig.For(300);
    rig.Raise(-.7f, -.08f, 160);
    rig.For(500);
    Check(!rig.jumps, "nor are forearms raised in front of the face");
}

void HandsInUse() {
    for (const char* uses : {R"(, "hands": ["cargo", "free"])", R"(, "hands": ["free", "cargo"])", R"(, "hands": ["free", "free"], "ladder": true)",
                             R"(, "hands": ["free", "free"], "rope": true)"}) {
        Rig rig(uses);
        Check(rig.Jump() == 0, std::string("not with ") + uses);
    }
    Rig unfocused;
    unfocused.hands.focused = false;
    Check(unfocused.Jump() == 0, "nor with the headset's own menu open");
}

// Hands over the head are near the ears and in front of the face, and mean nothing else then.
void NothingElse() {
    Rig rig;
    rig.For(200);
    rig.all = 0;
    Check(rig.Jump() == 1 && !(rig.all & (core::kScanButton | core::kPadB | core::kPadY | core::kPadRightShoulder)), "no scan, blow, draw or crouch");
}

}  // namespace

int main() {
#ifdef DS2VR_WITH_REPLAYS
    HisOwn();
    HisOwnWithAGun();
#endif
    OnlyInARun();
    HandsInUse();
    NothingElse();
}
