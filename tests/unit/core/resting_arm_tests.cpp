// An arm at rest asks for both eyes, on a card that has time for them, one that has not, and one that stops now and then.
#include "core/resting_arm.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

constexpr double kPair = 1. / 30, kRefresh = kPair / 3;

void Check(bool ok, const std::string& why) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", why.c_str());
    if (!ok) std::exit(1);
}

struct Card {
    int late = 0;  // of ten pairs with both eyes, how many take one refresh more. One eye is always in time
    core::RestingArm arm;
    double now = 100, owed = 0;
    int both = 0, changes = 0;
    bool was = false;

    void Go(double seconds, bool seen, bool quick = false) {
        for (const double end = now + seconds; now < end;) {
            const bool rests = seen && !quick && !arm.gives_way();
            changes += rests != was, was = rests, both += rests;
            owed += rests || quick ? late / 10. : 0;
            now += kPair + (owed >= 1 ? kRefresh : 0), owed -= owed >= 1;
            arm.Pair(now, kPair, seen, rests);
        }
    }
};

}  // namespace

int main() {
    Card idle;
    idle.Go(120, true);
    Check(!idle.arm.gives_way() && idle.changes == 1, "a card with time keeps both eyes for two minutes");

    Card full{4};  // 26.5 pairs a second
    full.Go(1.4, true);
    Check(!full.arm.gives_way(), "a new arm has both eyes first, also on a full card");
    full.Go(1, true);
    Check(full.arm.gives_way() && full.changes == 2, "then it gives way");
    full.Go(60, true);
    Check(full.arm.gives_way() && full.changes == 2, "and not back and forth, though the pairs are in time again");
    for (int i = 0; i < 20; ++i) full.Go(.6, false), full.Go(2, true);
    Check(full.changes == 2, "an arm that is back within a second is no new one");
    full.Go(1.2, false);
    Check(!full.arm.gives_way(), "one that has gone for longer");
    const int before = full.both;
    full.Go(10, true);
    Check(full.both - before > core::RestingArm::kBlock && full.arm.gives_way(), "is protected again, and gives way again");

    Card pieces{4};  // no visit is long enough by itself
    for (int i = 0; i < 6; ++i) pieces.Go(.8, true), pieces.Go(.3, false);
    Check(pieces.arm.gives_way(), "short looks at the same arm count together");

    Card stops;
    for (int i = 0; i < 40; ++i) {
        stops.Go(1.5, true);
        stops.now += .5;  // the game loads something
    }
    Check(!stops.arm.gives_way(), "stops of the game now and then are not the arm's doing");

    core::RestingArm uneven;  // refreshes of the headset: 1, 4, 4 is three pairs in the time of three
    double at = 100;
    for (int i = 0; i < 1200; ++i) uneven.Pair(at += kRefresh * (i % 3 ? 4 : 1), kPair, true, true);
    Check(!uneven.gives_way(), "pairs that come unevenly and yet all in time");

    core::RestingArm slow;
    for (int i = 0; i < 1200; ++i) slow.Pair(at += 1.025 * kPair, kPair, true, true);
    Check(!slow.gives_way(), "29.3 pairs a second are not worth the outline");
    for (int i = 0; i < 60; ++i) slow.Pair(at += 1.1 * kPair, kPair, true, true);
    Check(slow.gives_way(), "27.3 are");

    Card hand{4};
    hand.Go(20, true, true);
    Check(!hand.arm.gives_way(), "nor are pairs with both eyes for a quick hand");

    core::RestingArm untold;
    for (double now = 0; now < 20; now += 1) untold.Pair(now, 0, true, true);
    Check(!untold.gives_way(), "nothing is late while nobody says how long a pair has");
    return 0;
}
