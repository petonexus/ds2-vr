// Both eyes on a card that has time for them, one eye through a fight that has none for both, and both again after it, without going to and fro.
#include "core/relief.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

constexpr double kPair = 1. / 30;
constexpr float kFullCard = .83f;  // what Windows says of a card that never rests

void Check(bool ok, const std::string& why) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", why.c_str());
    if (!ok) std::exit(1);
}

// A place in which a pair with both eyes takes the card `both` ms and one with one eye `saves` less.
struct Game {
    double saves = 5.7, now = 100, turn = kPair;
    core::Relief relief{};
    bool known = true;   // whether Windows says how much the card works
    int pairs = 0, ones = 0, late = 0;

    void Go(double seconds, double both, double other = 0) {  // `other`: ms that a pair waits for something else than the card
        for (const double end = now + seconds; now < end; ++pairs) {
            const bool one = relief.one();
            const double works = (both - (one ? saves : 0)) / 1000, takes = std::max({turn, works, other / 1000});
            now += takes, ones += one, late += takes > 1.01 * turn;
            relief.Pair(now, turn, !one, true, known ? static_cast<float>(kFullCard * works / takes) : -1.f);
        }
    }
};

}  // namespace

int main() {
    Game calm;
    calm.Go(300, 31);
    Check(!calm.relief.changes(), "a card that has just time enough keeps both eyes");

    Game fight;
    fight.Go(10, 30), fight.Go(1, 38.5);
    Check(!fight.relief.one(), "a second of late pairs is no reason");
    fight.Go(1.5, 38.5);
    Check(fight.relief.one(), "but nearly two in a row are");
    fight.Go(60, 38.5);
    Check(fight.relief.changes() == 1, "and as long as both would be late one eye stays, though its own pairs are in time");
    const int late = fight.late;
    fight.Go(60, 33);
    Check(fight.relief.changes() == 1 && fight.late == late, "also where both would only just fit");
    fight.Go(4, 27);
    Check(fight.relief.one(), "room has to last");
    fight.Go(4, 27);
    Check(!fight.relief.one() && fight.relief.changes() == 2, "then both are back");
    fight.Go(60, 27);
    Check(fight.relief.changes() == 2 && fight.late == late, "for good");

    // Run S020, trial 2: open-ground at 90, 104, 90 and 80 refreshes a second.
    Game place;
    place.Go(10, 33.2), place.turn = 3. / 104, place.Go(4, 32);
    Check(place.relief.one() && place.relief.changes() == 1, "less time for a pair, and one eye comes");
    place.turn = kPair, place.Go(60, 33.2);
    Check(place.relief.one(), "where both would take all of the time they do not come back, though they were in time there before");
    place.turn = 3. / 80, place.Go(10, 33.2);
    Check(!place.relief.one() && place.relief.changes() == 2, "with an eighth more time they do");
    place.turn = kPair, place.Go(60, 33.2);
    Check(place.relief.changes() == 2, "and stay where they only just fit");

    // A fight with short breaths in it: both come back in each of them, and are late again. Less and less often.
    Game waves;
    double last = 0;
    unsigned seen = 0;
    double nearest = 1e9;
    for (int i = 0; i < 40; ++i)
        for (const double ms : {39., 27.}) {
            for (int k = 0; k < 70; ++k) {
                waves.Go(.1, ms);
                if (waves.relief.changes() == seen) continue;
                if (seen) nearest = std::min(nearest, waves.now - last);
                last = waves.now, seen = waves.relief.changes();
            }
        }
    Check(nearest >= core::Relief::kBetween - .1, "never two changes within some seconds: " + std::to_string(nearest));
    Check(waves.relief.changes() <= 14, "and the wait grows with each way back that did not hold: " + std::to_string(waves.relief.changes()) + " changes in nine minutes");
    waves.Go(100, 27);
    Check(!waves.relief.one(), "after it both are back");
    waves.Go(30, 27);
    Check(waves.relief.patience() == core::Relief::kPatience, "and the wait is the first one again");

    Game stops;
    for (int i = 0; i < 40; ++i) stops.Go(1.5, 30), stops.now += .5;  // the game loads something
    Check(!stops.relief.changes(), "stops of the game now and then are not the card's doing");

    Game waits;
    waits.Go(30, 25, 40);
    Check(!waits.relief.changes(), "nor are pairs that wait for something else while the card rests: one eye would not help them");

    Game blind;
    blind.known = false;
    blind.Go(5, 38.5);
    Check(blind.relief.one(), "where nobody knows how much the card works late pairs count by themselves");
    blind.Go(60, 25);
    Check(blind.relief.one(), "and both are not tried on the chance that they fit");

    core::Relief other;  // a fast turn or rain draws both eyes meanwhile
    double now = 100;
    const auto pairs = [&](int count, double takes, bool both, float busy, bool counts = true) { for (int i = 0; i < count; ++i) other.Pair(now += takes, kPair, both, counts, busy); };
    pairs(300, .0385, true, kFullCard, false);
    Check(!other.one(), "late pairs with both eyes for what he does are not this rule's to judge");
    pairs(80, .0385, true, kFullCard);
    Check(other.one(), "late");
    pairs(300, kPair, true, .5f);
    Check(other.one() && other.changes() == 1, "pairs of the other kind say nothing");
    for (int i = 0; i < 40; ++i) pairs(30, kPair, false, .5f), pairs(8, kPair, true, .5f, false);
    Check(other.one(), "nor do those of its own while a hand asks for both every second: the card's work is that of the two kinds together");
    pairs(300, kPair, false, .5f);
    Check(!other.one(), "those of its own alone do");
    std::puts("relief: all passed");
}
