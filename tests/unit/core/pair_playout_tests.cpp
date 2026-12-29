// The moment each refresh of the headset shows while the mod makes the frames between the game's pairs, in milliseconds here.
#include "core/pair_playout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <vector>

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_pairs.h"
#endif

namespace {

int g_failures = 0;

void Check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++g_failures;
}

constexpr double kTick = 1000 / 90., kOffset = 500'000;  // the display's clock starts somewhere else than the camera's

struct Pair {
    double drawn;
    int first;  // the refresh for which the card was done with it
    bool lost = false;  // the headset's thread stood still, and found only the pair after it
};

struct Shown {
    double display, moment;
    bool made;
    double newer;  // when the pair was drawn that this picture is, or is made towards
};

// What stood here until 23 December 2026: each pair's frames are counted from its own arrival.
std::vector<Shown> ByArrival(const std::vector<Pair>& pairs, double tick = kTick, double usual = 3 * kTick) {
    std::vector<Shown> shown;
    for (std::size_t i = 1; i + 1 < pairs.size(); ++i) {
        const double span = pairs[i].drawn - pairs[i - 1].drawn, delay = std::min(std::max(0., span - tick), usual - tick);
        for (int at = pairs[i].first; at < pairs[i + 1].first; ++at) {
            const double left = delay - (at - pairs[i].first) * tick;
            const bool plain = left < .25 * tick || left > span || span > 150;
            shown.push_back({at * tick, plain ? pairs[i].drawn : pairs[i].drawn - std::min(left, span - .25 * tick), !plain, pairs[i].drawn});
        }
    }
    return shown;
}

// As OwnFrames asks the clock, once for each refresh.
std::vector<Shown> ByClock(const std::vector<Pair>& pairs, double tick = kTick, double usual = 3 * kTick, bool goes_on = true) {
    core::PairPlayout clock;
    clock.GoOn(goes_on);
    std::vector<Shown> shown;
    struct Waits {
        double drawn;
        bool joins;  // its motion begins at the pair before it
    };
    std::deque<Waits> waiting;
    double before = 0, newest = 0;
    unsigned joined = 0;
    std::size_t next = 0;
    for (int at = pairs.front().first; at < pairs.back().first; ++at) {
        const double display = (kOffset + at * tick) / 1000;
        for (; next < pairs.size() && pairs[next].first <= at; ++next) {
            if (pairs[next].lost) continue;
            clock.Came(pairs[next].drawn / 1000, display, tick / 1000, usual / 1000);
            waiting.push_back({pairs[next].drawn, next && !pairs[next - 1].lost});
        }
        clock.Turn(display, tick / 1000);
        while (!waiting.empty() && (!newest || clock.Next(newest / 1000, waiting.size(), joined))) {
            const bool follows = newest && waiting.front().joins;
            before = newest, newest = waiting.front().drawn;
            waiting.pop_front();
            joined = follows ? joined + 1 : 0;
            clock.Reach((follows ? before : newest) / 1000, !waiting.empty());
        }
        if (shown.empty() && joined < clock.kJoined) continue;  // the first pairs have nothing to make frames from
        const auto moment = joined < clock.kJoined ? core::PairPlayout::Moment{} : clock.Between(before / 1000, newest / 1000);
        shown.push_back({at * tick, before + moment.part * (newest - before), !moment.plain, newest});
    }
    return shown;
}

struct Sum {
    double made = 0, plain = 0, repeated = 0;  // a second
    double rough = 0;                          // how far a step is from one refresh, in refreshes, root of the mean square
    double jumps = 0;                          // steps a second that are half a refresh off or more
    double behind = 0;                         // ms, on the average
    bool back = false;
};

Sum Add(const std::vector<Shown>& shown, double tick = kTick) {
    Sum sum;
    for (std::size_t i = 1; i < shown.size(); ++i) {
        const double step = (shown[i].moment - shown[i - 1].moment) / tick;
        if (std::abs(step) < 1e-3) ++sum.repeated;
        else ++(shown[i].made ? sum.made : sum.plain);
        sum.back |= step < -1e-3;
        sum.rough += (step - 1) * (step - 1);
        sum.jumps += std::abs(step - 1) >= .5;
        sum.behind += shown[i].display - shown[i].moment;
    }
    const double count = static_cast<double>(shown.size() - 1), seconds = count * tick / 1000;
    sum.made /= seconds, sum.plain /= seconds, sum.repeated /= seconds, sum.jumps /= seconds, sum.behind /= count;
    sum.rough = std::sqrt(sum.rough / count);
    return sum;
}

void Print(const char* name, const Sum& sum) {
    std::printf("  %-10s made %.1f, plain %.1f, repeated %.2f a second; unevenness %.2f, jumps %.2f a second; %.1f ms behind\n", name, sum.made,
                sum.plain, sum.repeated, sum.rough, sum.jumps, sum.behind);
}

// Numbers that are the same everywhere.
struct Dice {
    std::uint64_t state = 0x9e3779b97f4a7c15;
    double Even() {
        state ^= state << 13, state ^= state >> 7, state ^= state << 17;
        return static_cast<double>(state >> 11) / 9007199254740992.;
    }
    double Bell(double wide) {
        double sum = -6;
        for (int i = 0; i < 12; ++i) sum += Even();
        return sum * wide;
    }
};

// `card`: from the camera to a picture that can be shown. The headset's loop looks once in each refresh.
std::vector<Pair> Arrive(const std::vector<double>& cameras, double card, double tick = kTick, double card_wide = 0) {
    Dice dice;
    std::vector<Pair> pairs;
    for (const double drawn : cameras) {
        const int first = static_cast<int>(std::ceil((drawn + card + dice.Bell(card_wide)) / tick));
        pairs.push_back({drawn, pairs.empty() ? first : std::max(first, pairs.back().first + 1)});
    }
    return pairs;
}

#ifdef DS2VR_WITH_REPLAYS
std::vector<double> HisCameras(double wide) {
    Dice dice;
    std::vector<double> cameras{1000};
    for (const auto& stretch : his_pairs::kStretches) {
        const double start = cameras.back(), each = static_cast<double>(stretch.ms) / stretch.pairs;
        for (int i = 1; i <= stretch.pairs; ++i) cameras.push_back(std::max(cameras.back() + 29.17, start + i * each + dice.Bell(wide)));
    }
    return cameras;
}

// How old the newer pair of a refresh is, on the average, and what the camera's look ahead makes of the same refreshes.
struct Ages {
    double real = 0, lead = 0;
};

Ages Old(const std::vector<Shown>& shown) {
    Ages ages;
    core::ShownAge lead;
    for (const auto& at : shown) {
        lead.Saw((at.display - at.newer) / 1000);
        ages.real += (at.display - at.newer) / shown.size(), ages.lead += lead.seconds() * 1000 / shown.size();
    }
    return ages;
}

// The pairs of his session come again. Their exact times are not in its log, so each pair gets the pace of its own two seconds and
// a random 3 ms. That this is his session shows in the log's other sums, which the rule of that day must bring out by itself.
void HisSession() {
    const auto pairs = Arrive(HisCameras(3), 42);
    std::array<double, 8> after{};
    for (std::size_t i = 1; i < pairs.size(); ++i) after[static_cast<std::size_t>(std::min(pairs[i].first - pairs[i - 1].first, 7))] += 100. / (pairs.size() - 1);
    std::printf("  pairs after 2, 3, 4 refreshes: %.1f, %.1f, %.1f %%\n", after[2], after[3], after[4]);
    bool alike = true;
    for (int i = 0; i < 3; ++i) alike &= std::abs(after[static_cast<std::size_t>(i) + 2] - his_pairs::kAfter[i]) < 2;
    Check(alike, "the pairs come as unevenly as in his session");
    const auto arrival = ByArrival(pairs), clock = ByClock(pairs);
    const auto was = Add(arrival);
    Print("arrival", was);
    Check(std::abs(was.made - his_pairs::kMade) < 1 && std::abs(was.plain - his_pairs::kPlain) < 1 && std::abs(was.repeated - his_pairs::kRepeated) < 1,
          "the rule of that day gives the pictures that his log counted");
    const auto now = Add(clock);
    Print("clock", now);
    std::printf("  added delay %.1f ms\n", now.behind - was.behind);
    // The quicker hands have their price: with a wait of 6 ms these were 0.08 repeats and 0.4 uneven steps a second.
    Check(now.repeated < .9, "not one refresh in a hundred shows the last picture again");
    Check(now.rough < .4 * was.rough && now.jumps < .1 * was.jumps && !now.back, "the world moves on evenly");
    Check(now.behind - was.behind < kTick, "for less than one refresh of delay");
    const auto a = Old(arrival), b = Old(clock);
    std::printf("  the pair's head is %.1f ms old by arrival and %.1f by the clock; the camera looks %.1f and %.1f ahead\n", a.real, b.real, a.lead, b.lead);
    Check(b.real - a.real > 1 && b.real - a.real < kTick && std::abs(b.lead - b.real) < 1 && std::abs(a.lead - a.real) < 1,
          "the look ahead counts what the clock adds");
}

void OtherSessions() {
    // The card is late by itself too, and a rougher game.
    for (const double wide : {1., 5.}) {
        const auto pairs = Arrive(HisCameras(wide), 42, kTick, 2);
        const auto was = Add(ByArrival(pairs)), now = Add(ByClock(pairs));
        Print("arrival", was);
        Print("clock", now);
        Check(now.repeated < (wide < 3 ? .1 : .25) * was.repeated && now.rough < .5 * was.rough && now.behind - was.behind < 1.25 * kTick && !now.back,
              wide < 3 ? "an even game with an uneven card" : "a rough game");
    }
}
#endif

std::vector<double> Every(double each, int count, double from = 1000) {
    std::vector<double> cameras;
    for (int i = 0; i < count; ++i) cameras.push_back(from + i * each);
    return cameras;
}

void Steady() {
    const auto cameras = Every(3 * kTick, 200);
    const auto pairs = Arrive(cameras, 40);
    const auto was = Add(ByArrival(pairs));
    const auto shown = ByClock(pairs);
    const auto now = Add(shown);
    Print("arrival", was);
    Print("clock", now);
    Check(now.repeated < .3 && now.rough < .1 && std::abs(now.plain - 30) < 1 && std::abs(now.behind - was.behind) < 1,
          "a game that holds its pace loses nothing: two made pictures, then the pair's own, and no delay");
    for (const double tick : {1000 / 72., 1000 / 120.}) {
        const double usual = tick * std::lround(1000 / 30. / tick);
        const auto other = Arrive(Every(usual * 1.06, 300), 40, tick, 1);
        const auto a = Add(ByArrival(other, tick, usual), tick), b = Add(ByClock(other, tick, usual), tick);
        Print("arrival", a);
        Print("clock", b);
        Check(b.repeated < .5 && b.rough < .5 * a.rough && b.behind - a.behind < tick, tick > 10 ? "at 72 Hz" : "at 120 Hz");
    }
}

void Hitches() {
    auto cameras = Every(35.3, 60);
    for (std::size_t i = 30; i < cameras.size(); ++i) cameras[i] += 75;  // one pair took 110 ms
    const auto pairs = Arrive(cameras, 42);
    const auto shown = ByClock(pairs);
    int late = 0;
    bool forward = true;
    for (std::size_t i = 1; i < shown.size(); ++i) {
        const double step = (shown[i].moment - shown[i - 1].moment) / kTick;
        forward &= step > -1e-3 && step < 3.6;
        if (shown[i].display > pairs[30].first * kTick + 200 && shown[i].display - shown[i].moment > shown[60].display - shown[60].moment + kTick) ++late;
    }
    Check(forward, "after a hitch the world catches up without a leap");
    Check(!late, "and 0.2 s later the delay is what it was");

    const auto slow = Arrive(Every(50, 200), 42);
    const auto was = Add(ByArrival(slow)), now = Add(ByClock(slow));
    Check(now.behind - was.behind < kTick, "a game of 20 pairs a second does not add more than one refresh either");
}

// An even game now and then finishes a pair one refresh late: the hands must not pay a whole refresh for it. And once an uneven
// game is even again, the wait is soon over.
void WaitsNoMoreThanItMust() {
    auto pairs = Arrive(Every(3 * kTick, 400), 40);
    for (std::size_t i = 10; i < pairs.size(); i += 9) ++pairs[i].first;
    const auto was = Add(ByArrival(pairs)), now = Add(ByClock(pairs));
    Print("arrival", was);
    Print("clock", now);
    Check(now.behind - was.behind < 6.5 && now.repeated < .3 * was.repeated, "a few late pairs cost at most 6 ms");

    auto cameras = Every(35.3, 120);
    const double even = cameras.back();
    for (int i = 1; i < 200; ++i) cameras.push_back(even + i * 3 * kTick);
    const auto shown = ByClock(Arrive(cameras, 42));
    const auto delay = [&](double from) {
        double sum = 0;
        int count = 0;
        for (const auto& at : shown)
            if (at.display > even + from && at.display < even + from + 300) sum += at.display - at.moment, ++count;
        return sum / std::max(count, 1);
    };
    std::printf("  even again: %.1f ms behind at once, %.1f after a second, %.1f in the end\n", delay(0), delay(1200), delay(4000));
    Check(delay(1200) - delay(4000) < 2, "a second after the last uneven pair the wait is over");
}

// The hands answer as much later as the clock is behind the old rule. A game that holds 30 pairs a second pays next to nothing for it,
// also when the card is done just at the edge of a refresh, so that pairs come after two, three and four of them. Only a game that
// draws unevenly itself pays more. The trial of 23 December had 38, 160 and 39 of such pairs, standing still.
void TheHandIsAsQuick() {
    double most = 0, mean = 0, even = 0;
    for (const double edge : {-.6, -.3, 0., .3, .6}) {
        for (const double phase : {0., 4., 8.}) {
            const auto cameras = Every(3 * kTick, 600, 1000 + phase);
            const double card = std::ceil((1000 + phase + 36) / kTick) * kTick - 1000 - phase;  // done exactly at an edge
            const auto loose = Arrive(cameras, card + edge, kTick, .4), sure = Arrive(cameras, card - 4, kTick, .4);
            const auto cost = [](const std::vector<Pair>& pairs) { return Add(ByClock(pairs)).behind - Add(ByArrival(pairs)).behind; };
            most = std::max(most, cost(loose)), mean += cost(loose) / 15, even = std::max(even, std::abs(cost(sure)));
        }
    }
#ifdef DS2VR_WITH_REPLAYS
    const auto his = Arrive(HisCameras(3), 42);
    const double session = Add(ByClock(his)).behind - Add(ByArrival(his)).behind;
    std::printf("  the hands answer %.1f ms later in an even game, %.1f at the edge of a refresh (%.1f at most), %.1f in his session\n", even, mean, most, session);
#else
    std::printf("  the hands answer %.1f ms later in an even game, %.1f at the edge of a refresh (%.1f at most)\n", even, mean, most);
#endif
    Check(even < 1, "an even game costs the hands nothing");
    Check(mean < 3, "nor much where the card is done at the edge of a refresh");
#ifdef DS2VR_WITH_REPLAYS
    Check(session < 6.5, "and an uneven one no more than it must");
#endif
}

// The first pairs after a loading screen, or when the session opens again, may come slowly. The clock is far behind then, and has to
// come back: with 2 % of the time alone two pairs waited all along, and each one pushed the world on by a leap, for 2 to 9 seconds.
void ComesBack() {
    struct Slow {
        const char* name;
        int count;
        double each, card, first;  // ms; `first`: how much later the very first pair is
    };
    int most = 0;
    double longest = 0, behind = 0;
    for (const Slow& slow : {Slow{"2 at 10/s", 2, 100, 120, 0}, Slow{"10 at 10/s", 10, 100, 120, 0}, Slow{"5 at 8/s", 5, 125, 160, 0},
                             Slow{"10 at 7/s", 10, 1000 / 7., 200, 0}, Slow{"30 at 11/s", 30, 1000 / 11., 100, 0}, Slow{"first late", 0, 0, 0, 250}}) {
        for (const double quick : {3 * kTick, 1000 / 28.}) {
            std::vector<Pair> pairs;
            double drawn = 1000, end = 0;
            for (int i = 0; i < slow.count + 270; ++i) {
                const bool late = i < slow.count || (!i && slow.first > 0);
                const double done = drawn + (i < slow.count ? slow.card : 42) + (i ? 0 : slow.first);
                const int first = static_cast<int>(std::ceil(done / kTick));
                pairs.push_back({drawn, pairs.empty() ? first : std::max(first, pairs.back().first + 1)});
                if (late) end = done;
                drawn += i < slow.count ? slow.each : quick;
            }
            const auto shown = ByClock(pairs);
            int leaps = 0, soon = 0, then = 0;
            double last = 0, after = 0, normal = 0;
            for (std::size_t i = 1; i < shown.size(); ++i) {
                const double seconds = (shown[i].display - end) / 1000, lag = shown[i].display - shown[i].moment;
                if (seconds > 0 && seconds < 4 && std::abs((shown[i].moment - shown[i - 1].moment) / kTick - 1) >= .5) ++leaps, last = seconds;
                if (seconds > 1.5 && seconds < 2) after += lag, ++soon;
                if (seconds > 6) normal += lag, ++then;
            }
            after = after / std::max(soon, 1) - normal / std::max(then, 1);
            std::printf("  %-10s then %.0f/s: %d leaps in 4 s, the last after %.2f s; %.0f ms too late after 1.5 s\n", slow.name, 1000 / quick, leaps, last, after);
            most = std::max(most, leaps), longest = std::max(longest, quick > 34 ? 0 : last), behind = std::max(behind, after);
        }
    }
    Check(most <= 16 && longest < .7, "after a slow start the world goes on evenly at once");
    Check(behind < kTick, "and the hands are soon as quick as before");
}

// Three pairs of the trial of 23 December were lost, and each cost nine refreshes that showed the last picture again.
void Lost() {
    auto pairs = Arrive(Every(35.3, 200), 42);
    const auto whole = Add(ByClock(pairs));
    int count = 0;
    for (std::size_t i = 50; i < pairs.size(); i += 40, ++count) pairs[i].lost = true;
    const auto shown = ByClock(pairs);
    const auto sum = Add(shown);
    const double seconds = static_cast<double>(shown.size() - 1) * kTick / 1000, each = (sum.repeated - whole.repeated) * seconds / count;
    int still = 0, longest = 0;
    for (std::size_t i = 1; i < shown.size(); ++i) {
        still = std::abs(shown[i].moment - shown[i - 1].moment) < 1e-3 * kTick ? still + 1 : 0;
        longest = std::max(longest, still);
    }
    std::printf("  a lost pair: %.1f refreshes show the last picture again, %d in a row at most\n", each, longest);
    Check(each < 7.6 && !sum.back, "after a lost pair the next real pictures come at once");
}

// A pair that the card finishes one refresh too late: the world went on until it came, and does not leap when it does.
void GoesOn() {
    auto pairs = Arrive(Every(3 * kTick, 400), 40);
    int late = 0;
    for (std::size_t i = 40; i < pairs.size(); i += 40, ++late) ++pairs[i].first;  // too seldom for the clock to wait for them
    const auto furthest = [](const std::vector<Shown>& shown) {
        double most = 0;
        for (const auto& at : shown) most = std::max(most, at.moment - at.newer);
        return most;
    };
    const auto shown = ByClock(pairs);
    const auto sum = Add(shown);
    const auto beyond = std::count_if(shown.begin(), shown.end(), [](const Shown& at) { return at.moment > at.newer + 1e-3; });
    std::printf("  %d late pairs: %d refreshes beyond a pair, by %.1f ms at most; repeated %.2f, jumps %.2f a second\n", late,
                static_cast<int>(beyond), furthest(shown), sum.repeated, sum.jumps);
    Check(sum.repeated < .05 && sum.jumps < .05 && !sum.back, "a pair one refresh late is not seen");
    Check(beyond == late && furthest(shown) < 1.01 * kTick, "since only the picture before it goes on for that refresh");
    const auto stood = ByClock(pairs, kTick, 3 * kTick, false);
    const double seconds = static_cast<double>(stood.size()) * kTick / 1000;
    Check(furthest(stood) < 1e-3 && Add(stood).repeated * seconds > .9 * late && !Add(stood).back, "without that it stands for each of them, as before");
    for (std::size_t i = 100; i < pairs.size(); ++i) pairs[i].first += 30;  // the card stands still for a third of a second
    Check(furthest(ByClock(pairs)) < 1.01 * kTick, "in a stop it goes on for one refresh, not for all of them");
}

// At 90 Hz, pair 7973 on the board followed the previous one by 55.94 ms on screen with the cameras only 33.75 ms
// apart. The next two appeared 22.22 ms apart. Isolate that 5, 2, 2 sequence from the jitter of the other pairs.
void TwoTicksLate() {
    auto pairs = Arrive(Every(3 * kTick, 90), 40);
    pairs[44].first += 2;
    ++pairs[45].first;
    const auto shown = ByClock(pairs);
    const auto sum = Add(shown);
    Print("5, 2, 2", sum);
    double least = 1, most = 1, ahead = 0;
    for (std::size_t i = 1; i < shown.size(); ++i) {
        const double step = (shown[i].moment - shown[i - 1].moment) / kTick;
        least = std::min(least, step);
        most = std::max(most, step);
        ahead = std::max(ahead, (shown[i].moment - shown[i].newer) / kTick);
    }
    Check(least >= .35 && most < 1.5, "a pair two ticks late leaves a visible step on both ticks without a leap");
    Check(ahead <= 1.001 && std::abs(sum.behind - Add(ByClock(Arrive(Every(3 * kTick, 90), 40))).behind) < 1,
          "the extra step stays within one tick of motion and adds no lasting delay");
}

void TwoTicksLateWithCameraJitter() {
    for (const double jitter : {0.05, 0.01, 0.001}) {
        auto pairs = Arrive(Every(3 * kTick, 90), 40);
        // 0.56, 0.11 or 0.011 ms later. The same card completion ticks still apply.
        pairs[43].drawn += jitter * kTick;
        pairs[44].first += 2;
        ++pairs[45].first;
        const auto shown = ByClock(pairs);
        double least = 1, most = 1, ahead = 0;
        for (std::size_t i = 1; i < shown.size(); ++i) {
            const double step = (shown[i].moment - shown[i - 1].moment) / kTick;
            least = std::min(least, step);
            most = std::max(most, step);
            ahead = std::max(ahead, (shown[i].moment - shown[i].newer) / kTick);
        }
        std::printf("5, 2, 2 with camera %.4f ms late: min %.5f max %.5f ahead %.5f\n", jitter * kTick, least, most, ahead);
        Check(least >= .35 && most < 1.5 && ahead <= 1.001,
              "two late ticks still share the prediction budget with sub-millisecond camera jitter");
    }
}

// A late pair usually costs only one tick (4, 2). Keep ordinary, short predictions on time.
void OneTickLateWithRoom() {
    for (const double jitter : {.125, .1875}) {
        auto pairs = Arrive(Every(3 * kTick, 90), 40);
        pairs[43].drawn += jitter * kTick;
        ++pairs[44].first;
        const auto shown = ByClock(pairs);
        double worst = 0;
        for (std::size_t i = 1; i < shown.size(); ++i)
            worst = std::max(worst, std::abs((shown[i].moment - shown[i - 1].moment) / kTick - 1));
        std::printf("4, 2 with camera %.4f ms late: largest step error %.5f\n", jitter * kTick, worst);
        Check(worst <= jitter + .001, "a prediction well within the limit adds no step error to a one-tick delay");
    }
}

// One camera is 3.7 ms early, but each pair is available on its usual tick. At the last picture before the next
// pair the clock is a third of a tick past that early camera. Rounding it back shortens one step and lengthens the next.
void EarlyCamera() {
    auto pairs = Arrive(Every(3 * kTick, 90), 40);
    pairs[43].drawn -= kTick / 3;
    const auto shown = ByClock(pairs);
    double worst = 0;
    for (std::size_t i = 1; i < shown.size(); ++i)
        worst = std::max(worst, std::abs((shown[i].moment - shown[i - 1].moment) / kTick - 1));
    Check(worst < .1, "a slightly early camera with regular arrivals does not make the next two steps uneven");
}

void Stops() {
    core::PairPlayout clock;
    constexpr double tick = kTick / 1000;
    clock.Turn(5, tick);
    Check(clock.Between(1, 1.03).plain || clock.Between(1, 1.03).part >= 0, "nothing came yet");
    clock.Came(1, 5, tick, 3 * tick);
    clock.Turn(5 + tick, tick);
    Check(clock.Next(.9, 1) && clock.Between(.9, 1).plain, "the first pair is shown as it is");
    clock.Came(1.2, 5.2, tick, 3 * tick);
    clock.Turn(5.2, tick);
    Check(clock.Next(1, 1) && clock.Between(1, 1.2).plain, "nothing is made across a stop");
    clock.Turn(5.2 + tick, tick);
    clock.Turn(5.2 + 2 * tick, tick);
    clock.Came(1.2 + 3 * tick, 5.2 + 3 * tick, tick, 3 * tick);
    clock.Turn(5.2 + 3 * tick, tick);
    const auto first = clock.Between(1.2, 1.2 + 3 * tick);
    Check(!first.plain && first.part > .2 && first.part < .5, "two pairs in a row are enough again");
    clock.Turn(5.2 + 3 * tick, tick);
    Check(clock.Between(1.2, 1.2 + 3 * tick).part == first.part, "the same refresh asked for twice is one step");
    clock.Turn(5.2 + 4 * tick, 0);
    Check(clock.Between(1.2, 1.2 + 3 * tick).part == first.part, "an unknown refresh moves nothing");
    core::PairPlayout jumped;  // one display time is far too late, and the next ones are right again
    jumped.Came(1, 5, tick, 3 * tick);
    jumped.Turn(5, tick);
    jumped.Came(1 + 3 * tick, 5 + 3 * tick, tick, 3 * tick);
    jumped.Turn(5 + 18 * tick, tick);
    jumped.Turn(5 + 4 * tick, tick);
    jumped.Came(1 + 6 * tick, 5 + 6 * tick, tick, 3 * tick);
    jumped.Turn(5 + 5 * tick, tick);
    const auto held = jumped.Between(1 + 3 * tick, 1 + 6 * tick).part;
    jumped.Turn(5 + 6 * tick, tick);
    Check(jumped.Between(1 + 3 * tick, 1 + 6 * tick).part > held, "a display time that was wrong once does not stop the clock");
    clock.Reach(1.2 + 3 * tick);
    Check(clock.Between(1.2, 1.2 + 3 * tick).plain, "a pair shown as it is takes the clock with it");
    Check(clock.Next(1.2 + 3 * tick, 2) && !clock.Next(1.2 + 3 * tick, 1) && !clock.Next(1, 0), "one pair may wait, a second may not");
    Check(clock.Next(1.2 + 3 * tick, 1, 1) && !clock.Next(1.2 + 3 * tick, 0, 1), "without made frames the next pair does not wait");
}

}  // namespace

int main() {
#ifdef DS2VR_WITH_REPLAYS
    HisSession();
    OtherSessions();
#endif
    Steady();
    Hitches();
    WaitsNoMoreThanItMust();
    TheHandIsAsQuick();
    ComesBack();
    Lost();
    GoesOn();
    TwoTicksLate();
    TwoTicksLateWithCameraJitter();
    OneTickLateWithRoom();
    EarlyCamera();
    Stops();
    std::printf(g_failures ? "pair playout: %d checks failed\n" : "pair playout: all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
