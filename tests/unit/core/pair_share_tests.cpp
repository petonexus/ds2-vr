// The share that the game draws, with a card whose work for a pair is a part that never changes and one that goes with the pixels.
#include "core/pair_share.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>

namespace {

using core::PairShare;
constexpr double kPair = 1. / 30;

void Check(bool ok, const std::string& why) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", why.c_str());
    if (!ok) std::exit(1);
}

struct Walk {
    PairShare rule;
    double now = 100;
    int ups = 0, downs = 0, late = 0;
    float least = 1, most = 0;

    // `full`: the card's work at 100 %, as a part of the time of a pair. A fifth of it does not go with the pixels.
    void Go(double seconds, float full, float noise = 0) {
        float drawn = rule.share();  // the work that is seen is that of two pairs ago
        float before = drawn;
        for (const double end = now + seconds; now < end; now += kPair) {
            const float wave = noise * static_cast<float>(std::sin(now * 7.3) + std::sin(now * 23.1)) / 2;
            const float work = full * (.2f + .8f * before * before) * (1 + wave);
            late += work > 1;
            const float had = rule.share(), share = rule.See(now, work, work > 1);
            ups += share > had, downs += share < had;
            least = std::min(least, share), most = std::max(most, share);
            before = drawn, drawn = share;
        }
    }
};

}  // namespace

int main() {
    Walk easy;
    easy.Go(2.5, .6f);
    Check(easy.rule.share() == PairShare::kLeast && !easy.ups, "it takes seconds of room before anything grows");
    easy.Go(3, .6f);
    Check(easy.ups == 1 && std::abs(easy.rule.share() - .825f) < 1e-4f, "then one step");
    easy.Go(40, .6f);
    Check(easy.rule.share() == 1 && !easy.downs && easy.most <= 1, "and in the end all of it, and no more");

    easy.Go(.3, 1.05f);
    Check(easy.rule.share() < .92f && easy.downs <= 2, "in a heavy place it comes down within a third of a second");
    easy.Go(60, 1.05f);
    std::printf("heavy: share %.3f, %d up, %d down, %d pairs too long\n", easy.rule.share(), easy.ups, easy.downs, easy.late);
    Check(easy.late <= 6, "and only the pairs before the first change are too long");
    Check(easy.downs <= 3, "it does not go up and down in turn");

    Walk full;
    full.Go(60, 1.4f);
    Check(full.rule.share() == PairShare::kLeast && !full.ups && full.least >= PairShare::kLeast, "never below the least, however full the card is");

    for (const float work : {.7f, .8f, .85f, .9f, .95f, 1.f, 1.1f}) {
        Walk steady;
        steady.Go(300, work, .06f);
        std::printf("work %.2f: share %.3f, %d up, %d down, %d too long\n", work, steady.rule.share(), steady.ups, steady.downs, steady.late);
        Check(steady.downs <= 4 && !steady.late, "in a place that stays the same it finds its share and holds it");
    }

    Walk slope;
    slope.Go(60, .6f);
    for (float work = .6f; work < 1.05f; work += .01f) slope.Go(.25, work);
    Check(!slope.late, "a place that gets heavier over ten seconds costs no pair");

    // In one go: the same shares, sooner and with fewer changes of the size.
    for (const float work : {.6f, .8f, .9f, 1.f, 1.1f}) {
        Walk steps, leaps;
        leaps.rule.Leaps(true);
        leaps.Go(5.5, work, .06f);
        const int soon = leaps.ups;
        steps.Go(300, work, .06f), leaps.Go(294.5, work, .06f);
        std::printf("work %.2f: share %.3f in %d leaps, %.3f in %d steps\n", work, leaps.rule.share(), leaps.ups, steps.rule.share(), steps.ups);
        Check(soon <= 1 && std::abs(leaps.rule.share() - steps.rule.share()) < .026f && leaps.ups <= steps.ups && !leaps.downs && !leaps.late, "a leap ends where the steps do, and costs no pair");
    }
    Walk one;
    one.rule.Leaps(true), one.rule.Begin(9, .8f, .8f);
    one.Go(5.5, .45f);
    Check(one.ups == 1 && one.rule.share() > 1.2f, "with much room one leap is enough, also after a new beginning");

    // A menu: nobody calls it. What the card did there and right after it says nothing of the pairs.
    Walk menu;
    menu.Go(45, .6f);
    menu.now += 20;
    menu.Go(1, .6f);
    Check(menu.rule.share() == 1 && !menu.downs, "a menu changes nothing");
    Walk soon;
    soon.Go(2.9, .6f);
    soon.now += 20;
    soon.Go(2.5, .6f);
    Check(!soon.ups, "and the seconds of room begin again after it");

    // The most that he wants holds at once, and below the least there is nothing to find.
    Walk his;
    his.rule.Limit(.9f);
    his.Go(60, .5f);
    Check(his.rule.share() == .9f && his.most <= .9f, "no more than he wants, however much room there is");
    his.rule.Limit(.8f);
    Check(his.rule.share() == .8f, "and less of it at once");
    his.Go(20, .5f), his.Go(5, 1.3f);
    Check(his.rule.share() == .8f && his.least >= .8f, "at the least it stays, with room or without");
    his.rule.Limit(.6f);
    his.Go(20, .2f), his.Go(5, 1.4f);
    Check(his.rule.share() == .6f, "a share under the least is his to choose");
    his.rule.Limit(1);
    Check(his.rule.share() == .8f, "and with it gone the least holds again");
    his.rule.Limit(1, .9f);
    his.Go(5, 1.3f);
    Check(his.rule.share() == .9f, "what he chose as the least holds with a full card too");
    his.Go(60, .3f);
    Check(his.rule.share() == 1, "and goes up with room");

    // An eye alone may be wider than its tile: with a card that has time for it, half as wide again, and back at once when that ends.
    Walk wide;
    wide.rule.Limit(9);
    wide.Go(120, .45f);
    Check(wide.rule.share() == PairShare::kMost && std::abs(wide.most * wide.most - 1.5f) < .001f && !wide.downs, "past all of it, up to half as many pixels again");
    wide.Go(1, .95f);
    Check(wide.rule.share() < 1.02f && wide.late <= 6, "and a heavy place takes that back first");
    wide.rule.Limit(1);
    Check(wide.rule.share() <= 1, "without a wider eye all of it is the most");

    PairShare odd;
    const float share = odd.See(1, std::numeric_limits<float>::quiet_NaN(), true);
    Check(share == PairShare::kLeast && odd.See(.5, 5, true) == share, "a clock or a reading that is none is left out");

    // The processor was late, and the card had time.
    Walk rest;
    rest.Go(60, .5f);
    for (int i = 0; i < 60; ++i) rest.rule.See(rest.now += kPair * 2, .3f, true);
    Check(rest.rule.share() == 1, "a late pair is no reason while the card rests");

    // His session of 25 December: work of uneven pieces with room on the whole, and now and then one pair late for another cause.
    Walk his_way;
    his_way.Go(60, .7f);
    const float had = his_way.rule.share();
    for (int i = 0; i < 900; ++i) his_way.rule.See(his_way.now += kPair, i % 60 == 59 ? .9f : i % 2 ? .62f : .78f, i % 60 == 59);
    Check(his_way.rule.share() >= had, "one late pair with a heavy piece of work takes nothing while the card has room");
    for (int i = 0; i < 6; ++i) his_way.rule.See(his_way.now += kPair, .9f, true);
    Check(his_way.rule.share() < had, "a row of them does");
}
