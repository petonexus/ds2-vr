// One camera for each head under a frame generator, with the rates of the session of 21 December 2026: 90 Hz, a headset loop of
// three pulses, a game that could draw 40 pairs a second and whose picture is ready 20 to 24 ms after its camera. Then with others.
#include "core/fresh_head.h"
#include "ds2/eyes.h"
#include "ds2/qpc.h"

#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <thread>
#include <utility>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "fresh head: %s\n", why);
    std::exit(1);
}

struct Flow {
    double loops = 0, drawn = 0;  // a second
    double uneven = 0;            // the part of the loops whose picture is not exactly one head newer than the last one's
    double held = 0;              // the longest stand of the camera
    double late = 0;              // loops a second that came a pulse or more too late
};

// The game starts a picture every `pair` seconds at best, and each is ready `ready` seconds after its camera. The headset loop
// runs at a pulse, `pulses` after the last one or later, and only once a new picture is there: it takes the newest and sends a
// head. Every five seconds the game loses 40 ms. `catches_up`: the loop after a late one may come at the next pulse.
// `wild`: how much later than that a picture can be ready, now more and now less.
Flow Play(double pair, double ready, int pulses, bool paced, double pulse = 1. / 90, double seconds = 30, bool catches_up = false,
          double wild = 0) {
    constexpr double step = .0002, begun = 10;
    const auto jitter = [](std::size_t i, double most) { return most * std::sin(static_cast<double>(i) * 2.399); };
    struct Picture { double at; std::uint64_t head; };
    std::vector<Picture> pictures;
    std::vector<std::uint64_t> shown;
    core::UsualLoop usual;
    core::FreshHead gate;
    Flow out;
    std::uint64_t head = 1;
    std::size_t taken = 0;  // of the pictures
    bool late = false;
    double until = 0, last = begun, due = 0, camera = begun + .001, waiting = 0;
    for (double now = begun; now < begun + seconds; now += step) {
        std::size_t ready_now = taken;
        while (ready_now < pictures.size() && pictures[ready_now].at <= now) ++ready_now;
        if (!due && ready_now > taken)
            due = std::ceil(std::max(last + (late ? 1 : pulses) * pulse, now) / pulse - 1e-6) * pulse + std::abs(jitter(shown.size(), .0012));
        if (due && now >= due) {
            taken = ready_now;
            if (now > begun + 2) shown.push_back(pictures[taken - 1].head);
            if (now > begun + 2 && now - last > (pulses + .5) * pulse) ++out.late;
            late = catches_up && now - last > (pulses + .5) * pulse;
            last = std::floor(due / pulse + 1e-6) * pulse;
            due = 0;
            ++head;
            until = usual.Next(now, pulse);
        }
        if (now < camera) continue;
        if (paced && gate.Left(now, head, until) > 0) {
            if (!waiting) waiting = now;
            continue;
        }
        if (waiting) out.held = std::max(out.held, now - waiting);
        gate.Draw(now, head, waiting > 0);
        waiting = 0;
        const double hitch = std::fmod(now, 5.) < pair ? .040 : 0;
        const double more = wild * std::pow(std::sin((now - begun) * 17.3), 2);
        pictures.push_back({now + ready + more + hitch + jitter(pictures.size(), .002), head});
        camera = now + pair + hitch + jitter(pictures.size(), .001);
    }
    int uneven = 0;
    for (std::size_t i = 1; i < shown.size(); ++i) uneven += shown[i] != shown[i - 1] + 1;
    out.uneven = static_cast<double>(uneven) / static_cast<double>(shown.size());
    out.loops = static_cast<double>(shown.size()) / (seconds - 2);
    out.drawn = static_cast<double>(pictures.size()) / seconds;
    out.late /= seconds - 2;
    return out;
}

void HisSession() {
    const Flow before = Play(.025, .022, 3, false), after = Play(.025, .022, 3, true);
    std::printf("his session: %.1f loops of %.1f pairs/s, %.0f%% uneven; gated %.1f of %.1f, %.0f%% uneven, held %.1f ms\n",
                before.loops, before.drawn, before.uneven * 100, after.loops, after.drawn, after.uneven * 100, after.held * 1000);
    Check(before.uneven > .33 && before.drawn > before.loops * 1.28, "the beat of the session is in the model");
    Check(after.uneven < .03, "each picture moves by the turn of one headset loop");
    Check(after.drawn < after.loops * 1.02 && after.loops > .985 * before.loops, "every pair is shown, and none is missing");
    Check(after.held < .034, "the camera never stands longer than one loop");
}

// Seen on 2026-12-22 with Hybrid 3x: loops of 3 pulses, one of 4, one of 1, then 3 again. The rule took the 1 for the usual loop,
// every wait ended before its head, and it rested for ten seconds. The game drew 43 pairs for 30 loops, and OFXR refuses the motion
// vectors of a pair whose forerunner it never got.
void AHitchIsForgotten() {
    const Flow before = Play(.023, .022, 3, false, 1. / 90, 30, true), after = Play(.023, .022, 3, true, 1. / 90, 30, true);
    std::printf("catching up after a hitch: %.1f loops of %.1f pairs/s, %.0f%% uneven; gated %.1f of %.1f, %.0f%% uneven\n",
                before.loops, before.drawn, before.uneven * 100, after.loops, after.drawn, after.uneven * 100);
    Check(before.drawn > before.loops * 1.3, "without the rule the game draws ahead");
    Check(after.drawn < after.loops * 1.04 && after.uneven < .06, "one short loop does not stop the rule");
    Check(after.loops > .97 * before.loops, "nor does it cost the headset loops");
}

// A PC that also records and streams: a pair every 24 or 28 ms, each ready after 24 to 46 ms, around the 37 at which a wait ends.
void ALoadedPc() {
    double free = 0, gated = 0, worst = 0;
    int cases = 0;
    for (const bool catches_up : {true, false}) for (const int pair : {24, 28}) for (const int ready : {24, 26, 28, 30, 32, 34}) {
        const auto play = [&](bool paced) { return Play(pair * .001, ready * .001, 3, paced, 1. / 90, 62, catches_up, .012).late; };
        const double before = play(false), after = play(true);
        free += before, gated += after, worst = std::max(worst, after - before), ++cases;
    }
    std::printf("a loaded PC: %.2f late loops a second, gated %.2f, at worst %.2f more\n", free / cases, gated / cases, worst);
    Check(gated / cases < free / cases + 1.2, "the rule steps aside when many pictures come just too late");
}

// Whatever the card manages and however late its picture is, the gate must not cost the headset a loop. A pair that takes 32 to
// 38 ms from its head is the hard one: held for its head, it would come just after the third pulse every time.
void NeverSlower() {
    double worst = 1;
    for (const double pulse : {1. / 72, 1. / 90, 1. / 120}) for (const int pulses : {2, 3, 4}) for (const int pair : {16, 20, 24, 28, 32, 40, 55})
        for (const int late : {0, 4, 8, 12, 16, 20}) {
            const double p = pair * .001, ready = std::max(.014, p - .006) + late * .001;
            if (ready > 2 * p) continue;  // the game has no more than two pictures on the way
            const Flow before = Play(p, ready, pulses, false, pulse, 24), after = Play(p, ready, pulses, true, pulse, 24);
            if (after.loops / before.loops < .96 || after.uneven > before.uneven + .10)
                std::printf("%.0f Hz, %d pulses, a pair in %d ms, ready after %.0f: %.1f loops from %.1f, uneven %.2f from %.2f\n",
                            1 / pulse, pulses, pair, ready * 1000, after.loops, before.loops, after.uneven, before.uneven);
            worst = std::min(worst, after.loops / before.loops);
        }
    std::printf("the worst case keeps %.1f%% of the loops\n", worst * 100);
    Check(worst > .95, "no speed of the game loses loops to the gate");
}

// The slow minute of the session of 22 December 2026, 10:25 to 11:47 of its recording. One card draws the game's pairs and makes the
// generator's frames, in the order they were asked for. `pair` and `loop`: the seconds each takes there. With 17.5 and 12 the model
// gives what the headset's report says: 30 pairs for 30 loops at 85 % with the rule; 38 to 43 pairs for 20 to 25 loops without it. The
// generator starts a loop at a pulse, three after the last or one after a late one, when a new pair is there and its last work is done.
struct Second { int loops = 0, pairs = 0; };
std::vector<Second> OneCard(double pair, double loop, double open, double shut, double seconds) {
    constexpr double step = .0002, pulse = 1. / 90, record = .012, timer = .0008;
    struct Picture { double at; std::uint64_t head; };
    std::vector<Second> out(static_cast<std::size_t>(seconds));
    std::vector<Picture> pictures;
    core::UsualLoop usual;
    core::FreshHead gate;
    std::size_t taken = 0, loops = 0;
    std::uint64_t head = 1;
    double card = 0, camera = 0, last = 0, done = 0, until = 0, let_go = 0;
    bool late = false, waited = false;
    const auto uneven = [](std::size_t i, double by) { return 1 + .15 * std::sin(static_cast<double>(i) * by); };
    for (double now = step; now < seconds; now += step) {
        auto& second = out[static_cast<std::size_t>(now)];
        std::size_t ready = taken;
        while (ready < pictures.size() && pictures[ready].at <= now) ++ready;
        const double tick = std::floor(now / pulse) * pulse;
        if (ready > taken && now >= done && now - tick < step && tick > last + (late ? .5 : 2.5) * pulse) {
            late = tick - last > 3.5 * pulse;
            last = tick;
            taken = ready;
            ++head, ++second.loops;
            until = usual.Next(now, pulse);
            done = card = std::max(card, now) + loop * uneven(loops++, 2.4);
        }
        if (now < camera) continue;
        const auto sent = now >= open && now < shut ? 0 : head;  // open to shut: nothing holds the camera
        if (gate.Left(now, sent, until, usual.seconds()) > 0) {
            waited = true;
            let_go = now + timer;
            continue;
        }
        if (now < let_go && sent == pictures.back().head) continue;  // a wait that nobody ends is a little longer than asked
        gate.Draw(now, sent, waited);
        waited = false;
        ++second.pairs;
        card = std::max(card, now + record) + pair * uneven(pictures.size(), 1.7);
        // The game has no more than two pictures on the way.
        camera = std::max(now + record, pictures.empty() ? 0 : pictures.back().at);
        pictures.push_back({card, head});
    }
    return out;
}

void TheSlowMinute() {
    const auto rate = [](const std::vector<Second>& all, std::size_t from, std::size_t to) {
        Second sum;
        for (auto i = from; i < to; ++i) sum.loops += all[i].loops, sum.pairs += all[i].pairs;
        const double n = static_cast<double>(to - from);
        return std::pair{sum.loops / n, sum.pairs / n};
    };
    for (const auto& [pair, loop] : {std::pair{.0175, .0115}, {.0175, .012}, {.018, .0115}, {.018, .012}, {.019, .009}, {.020, .010}}) {
        const auto all = OneCard(pair, loop, 10, 23, 90);
        const auto [free_loops, free_pairs] = rate(all, 12, 23);
        const auto [loops, pairs] = rate(all, 25, 90);
        std::printf("a card with %.1f ms a pair and %.1f ms a loop: let go %.1f loops of %.1f pairs, held again %.1f of %.1f\n",
                    pair * 1000, loop * 1000, free_loops, free_pairs, loops, pairs);
        Check(free_loops < 25 && free_pairs > 38, "a game that is let go takes the card from the generator, as in the session");
        Check(loops > 28.5 && pairs < 32.5, "two seconds after it is held again the generator has its pace back");
    }
    const auto [loops, pairs] = rate(OneCard(.0175, .012, 0, 0, 60), 2, 60);
    Check(loops > 28.5 && pairs < 32.5, "and a game that is never let go keeps it");
}

void Edges() {
    using core::FreshHead;
    FreshHead gate;
    Check(gate.Left(5, 0, 0) == 0, "no head: draw");
    Check(gate.Left(5, 7, 5.03) == 0, "a head it never drew: draw");
    gate.Draw(5, 7, false);
    Check(std::abs(gate.Left(5.01, 7, 5.03) - .020) < 1e-9, "the same head: wait until the next one is due");
    Check(gate.Left(5.01, 8, 5.04) == 0, "a new head ends the wait");
    Check(gate.Left(5.03, 7, 5.03) == 0 && gate.Left(9, 7, 5.03) == 0, "a headset that stopped asking never holds the game");
    Check(gate.Left(4, 7, 5.03) == 0, "a clock that went back never holds the game");
    Check(gate.Left(5.01, 0, 0) == 0, "tracking lost or a panel opened during the wait: draw");
    Check(gate.Left(5.01, 7, 0) == 0, "no loop measured yet: draw");
    for (int i = 0; i < 3; ++i) {
        Check(gate.Left(6, 7, 6.03) > 0, "a wait in vain can be a hitch");
        gate.Draw(6, 7, true);
    }
    Check(gate.Left(6.3, 7, 6.33) == 0, "three close together: the gate rests");
    Check(gate.Left(6.3 + FreshHead::kRest, 7, 6.33 + FreshHead::kRest) > 0, "and tries again later");
    FreshHead poor;
    double clock = 20;
    const auto rest = [&] {
        for (int i = 0; i < 3 && poor.Left(clock, 7, clock + .03) > 0; ++i) poor.Draw(clock, 7, true);
        const double from = clock;
        while (poor.Left(clock, 7, clock + .03) == 0) clock += .01;
        return static_cast<int>(std::lround(clock - from));
    };
    poor.Draw(clock, 7, false);
    Check(rest() == 1 && rest() == 2 && rest() == 4 && rest() == 8 && rest() == 10 && rest() == 10, "each rest that changed nothing is followed by a longer one");
    for (std::uint64_t i = 1; i <= FreshHead::kGood; ++i) poor.Draw(clock, 7 + i, true);
    poor.Draw(clock, 7, false);
    Check(rest() == 1, "after three seconds of good waits the next rest is short again");
    FreshHead tired;
    tired.Draw(30, 7, false);
    for (int i = 0; i < 3; ++i) tired.Draw(30, 7, true);
    constexpr double third = 1. / 30;
    Check(std::abs(tired.Left(30.02, 7, 30.03, third) - (FreshHead::kPace * third - .02)) < 1e-9, "a gate that rests still draws no more pairs than loops");
    Check(tired.Left(30.02, 8, 30.05, third) > 0, "whatever head came");
    Check(tired.Left(30.034, 7, 30.05, third) == 0, "a game that is slower than the loop is never held");
    Check(tired.Left(30.02, 0, 0, third) == 0 && tired.Left(29, 7, 29.03, third) == 0, "nor one without a head, or on a clock that went back");
    FreshHead mixed;
    std::uint64_t head = 1;
    for (int i = 1; i < 100; ++i) {
        mixed.Draw(i, i % 10 ? ++head : head, true);
        Check(mixed.Left(i + .01, head, i + .03) > 0, "one hitch among good waits is forgiven");
    }

    core::UsualLoop loop;
    constexpr double pulse = 1. / 90;
    Check(loop.Next(5, pulse) == 0, "the first head says nothing about the loop");
    Check(std::abs(loop.Next(5 + 3 * pulse, pulse) - (5 + 6 * pulse + .004)) < 1e-9, "the next head is due one loop later, and a little");
    Check(std::abs(loop.Next(5 + 7 * pulse, pulse) - (5 + 10 * pulse + .004)) < 1e-9, "one long loop does not make it the usual one");
    double at = 5 + 7 * pulse, due = 0;
    for (int i = 0; i < 100; ++i) due = loop.Next(at += 4 * pulse, pulse);
    Check(std::abs(due - at - 4 * pulse - .004) < 1e-9, "a generator that runs slower from now on is followed");
    core::UsualLoop snow;  // 2.2 seconds of the layer's own log, 2026-12-22, with the card at 93 %
    double sent = 50;
    snow.Next(sent, pulse);
    for (int i = 0; i < 30; ++i) snow.Next(sent += 3 * pulse, pulse);
    for (const double pulses : {2.5, 3., 3., 3., 3., 2.6, 3., 3., 5.5, 1.7, 3., 3., 8.1, 1.8, 3.1, 3., 3., 3., 3., 3., 4.5, 1.2, 3., 3., 3., 4.9, 1.9, 3., 3.}) {
        const double next = snow.Next(sent += pulses * pulse, pulse);
        Check(std::abs(next - sent - 3 * pulse - .004) < 1e-9, "a bad second full of late and short loops leaves the usual one alone");
    }
    Check(loop.Next(at + 3, pulse) == 0 && loop.Next(at + 3, pulse) == 0, "a pause or a repeated time is no loop");
    Check(loop.Next(at + 3.03, 0) == 0, "nor is one without the display's pulse");
    Check(loop.Next(at + 3.18, 1. / 20) <= at + 3.18 + core::UsualLoop::kLongest + 1e-9, "and nothing waits longer than 50 ms");
}

// The clock of the mod: the camera thread really stands still, and each way out really lets it go.
void OnThreads() {
    ds2::PairClock clock;
    const auto drawing = [] { ds2::GameEyes().Drew(true, GetTickCount64()); };
    drawing();
    Sleep(200);
    drawing();
    const auto camera = [&] {
        drawing();
        const double began = ds2::QpcSeconds();
        clock.BeforeCamera();
        return ds2::QpcSeconds() - began;
    };
    clock.Start(false, false);
    clock.Pulse(11'111'111, true);
    camera();
    camera();
    Check(!clock.waits(), "without a generator the gate does nothing");
    clock.Start(false, true);
    clock.Pulse(11'111'111, true);
    camera();
    camera();
    Check(!clock.waits(), "no loop was measured yet: nothing waits");

    // Loops of four pulses: a camera that nobody lets go stands for 45 ms or more, every time. The headset's thread runs already,
    // and one good try is enough: on a busy computer a thread can start or wake 50 ms late.
    const auto lets_go = [&](const std::function<void()>& release, bool panel = false) {
        for (int i = 0; i < 20; ++i) {
            clock.Start(false, true);
            clock.Pulse(11'111'111, true, panel);
            Sleep(45);
            clock.Pulse(11'111'111, true, panel);
            camera();
            Check(!clock.waits(), "the first camera of a head does not wait");
            std::atomic<bool> ready = false, go = false;
            std::jthread headset([&] {
                ready = true;
                while (!go) YieldProcessor();
                Sleep(5);
                release();
            });
            while (!ready) Sleep(0);
            go = true;
            const double held = camera();
            headset.join();
            if (clock.waits() == 1 && held > .003 && held < .035) return true;
        }
        return false;
    };
    Check(lets_go([&] { clock.Pulse(11'111'111, true); }), "the second camera of a head waits for the next one, and no longer");
    const auto waited = clock.waits();
    clock.Pulse(11'111'111, true);
    camera();
    Check(clock.waits() == waited, "no wait when a head already came");
    Check(lets_go([&] { clock.Pulse(11'111'111, false); }), "a flat screen or lost tracking lets the camera go at once");
    const auto waits = clock.waits();
    camera();
    Check(clock.waits() == waits, "and it does not wait while the world is away");
    Check(lets_go([&] { clock.Pulse(11'111'111, true, true); }, true), "behind an open panel the second camera of a head waits too");
    Check(lets_go([&] { clock.Stop(); }), "the end of the session lets the camera go");
    clock.Pulse(11'111'111, true);
    const auto stopped = clock.waits();
    camera();
    camera();
    Check(clock.waits() == stopped, "a stopped session holds nothing");
}

}  // namespace

int main() {
    HisSession();
    TheSlowMinute();
    AHitchIsForgotten();
    ALoadedPc();
    NeverSlower();
    Edges();
    OnThreads();
}
