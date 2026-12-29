// The watch that finds the share of the eyes: what it takes for the card's work, and what it leaves out.
#include "ds2/share_watch.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using ds2::ShareWatch;

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "%s\n", why);
    std::exit(1);
}

struct Card {
    ShareWatch watch;
    double now = 50, work = 0;
    ShareWatch::Pairs pairs{true, 1. / 30, 1. / 30, 77, true};
    bool known = true, free = true, leaps = false;
    float least = .8f, most = 1;
    bool whole = false;  // it begins with all of the picture, as in the game; else at the least, for the way up from there
    int long_ones = 1;  // looks until a piece of work is done and counted
    int looked = 0;
    double counted = 0;
    std::vector<float> given;

    ShareWatch::Ports Ports() {
        return {[this] { return known ? std::optional(static_cast<std::int64_t>(counted * 1e7) - 500) : std::nullopt; }, [this] { return pairs; },
                [this] { return free; }, [this] { return least; }, [this] { return most; }, [this](float share) { return free && (given.push_back(share), true); }, [this] { return now; }, {}, [this] { return leaps; }};
    }
    ShareWatch::Ports Least() {
        auto ports = Ports();
        ports.most = ports.least;
        return ports;
    }
    // The card works for `part` of the time.
    void Go(double seconds, double part) {
        const auto ports = Ports();
        if (!looked && !whole) watch.Look(Least());
        for (const double end = now + seconds; now < end;) {
            watch.Look(ports);
            now += .033, work += .033 * part;
            if (++looked % long_ones == 0) counted = work;
        }
    }
};

}  // namespace

int main() {
    Card easy;
    easy.Go(8, .5);
    Check(easy.given.size() == 3 && easy.given.front() == .8f && std::abs(easy.given.back() - .85f) < 1e-4f,
          "it begins at the least, and a card with room gets a step for every three seconds of it");
    const auto told = easy.watch.Json();
    Check(told.find("\"ups\": 2") != std::string::npos && told.find("\"card_percent\": 50") != std::string::npos && told.find("\"pair\": 77") != std::string::npos,
          "the status tells the share, the card's work and the changes");

    Card leaps;
    leaps.leaps = true;
    leaps.Go(8, .5);
    Check(leaps.given.size() == 2 && leaps.given.back() == 1, "and one that may leap is there after the first three");

    Card still;
    still.most = .8f;
    still.Go(12, .3);
    Check(still.given == std::vector{.8f}, "a form that has no use for more stays at the player's own, with any room");
    still.most = 1;
    still.Go(8, .3);
    Check(still.given.size() > 1 && still.given.back() > .8f, "another form goes up from there");
    still.most = .8f;
    still.Go(.1, .3);
    Check(still.given.back() == .8f, "and back in the first it is the player's own at once");

    easy.pairs.drawn = false;
    easy.Go(30, .1);
    Check(easy.given.size() == 3, "a menu or a scene is not looked at");
    easy.pairs.drawn = true;
    easy.Go(.2, 1);
    Check(easy.given.size() == 3 || easy.given.back() < .84f, "and what the card did there does not count for the pairs after it");

    easy.Go(1, 1);
    Check(easy.given.back() == core::PairShare::kLeast, "a full card brings it down");

    // The same work in pieces that take seven looks each: the count stands still for six of them.
    Card coarse;
    coarse.long_ones = 7;
    coarse.Go(12, .7);
    Check(coarse.given.back() > .8f, "work in long pieces is no more than it is");
    coarse.Go(3, 1);
    Check(coarse.given.back() == core::PairShare::kLeast, "and no less");

    Card two;
    two.pairs.alone = false;
    two.Go(.5, .7);
    Check(two.watch.busy() < 0, "nobody knows the card's work before it was read twice");
    two.Go(4, .7);
    Check(std::abs(two.watch.busy() - .7f) < .05f && two.given.size() == 1, "with both eyes the panel still learns how full the card is, and the share stays");
    two.known = false;
    two.Go(2, .7);
    Check(two.watch.busy() < 0, "and it says nothing once Windows does not");

    Card more;
    more.Go(5, .5);
    more.least = .95f;
    more.Go(.1, 1);
    Check(more.given.back() == .95f, "what the player chooses holds at once");
    more.Go(10, 1);
    Check(more.given.back() == .95f, "and a full card takes nothing from it");
    more.Go(60, .3);
    Check(more.given.back() == 1, "with room it goes on from there up to the whole size");
    Card weak;
    weak.least = .6f;
    weak.Go(5, .5);
    Check(weak.given.front() == .6f && weak.given.back() > .6f, "a card for which he chose less starts there too");

    Card late;
    late.Go(8, .5);
    late.pairs.last = 2.5 / 30;
    late.Go(1, .85);
    Check(late.given.back() < .84f, "a pair that took longer than its turn counts when the card was at work");
    Card other;
    other.Go(8, .5);
    other.pairs.last = 2.5 / 30;
    other.Go(1, .5);
    Check(other.given.back() > .84f, "and not when it had time");

    Card chosen;
    chosen.Go(8, .5);
    chosen.free = false;
    chosen.Go(20, .1);
    Check(chosen.given.size() == 3 && chosen.watch.Json().find("\"found\": false") != std::string::npos, "a choice of the player is left alone");
    chosen.free = true;
    chosen.Go(.1, .1);
    Check(chosen.given.size() == 4 && std::abs(chosen.given.back() - .85f) < 1e-4f, "and once there is none any more it goes on from what it had");

    Card whole;
    whole.whole = true;
    whole.Go(20, .6);
    Check(whole.given == std::vector{1.f}, "a card with room draws one eye whole from the first pair, with no step on the way");
    whole.Go(.5, 1);
    Check(whole.given.back() < .95f && whole.given.size() <= 3, "and one that is full comes down within half a second");

    // Both eyes while he looks around fast, which the card can only just do.
    Card around;
    around.Go(8, .5);
    const auto Around = [](Card& card, double seconds, double calm) {
        card.pairs.alone = false, card.pairs.last = 1.6 / 30;
        card.Go(seconds, 1);
        card.pairs.alone = true, card.pairs.last = 1. / 30;
        card.Go(calm, .5);
    };
    for (int i = 0; i < 6; ++i) Around(around, .5, .8);
    Check(around.given.size() == 4 && std::abs(around.given.back() - .875f) < 1e-4f,
          "a look around takes nothing from one eye, and its seconds of room go on after it as if there had been none");
    around.pairs.alone = false;
    around.Go(20, .1);
    Check(around.given.size() == 4, "and nothing is found while both are drawn");
    around.pairs.alone = true;
    around.Go(2, 1);
    Check(around.given.back() == .8f, "a card that is full with one eye brings its share down as ever");

    Card pieces;
    pieces.long_ones = 11;  // .36 seconds, longer than the watch lets pass after a change of the kind
    pieces.Go(12, .5);
    const float had = pieces.given.back();
    for (int i = 0; i < 8; ++i) {
        Around(pieces, .4 + .033 * i, 0);
        pieces.pairs.last = 1.6 / 30;  // the last pair with both eyes is still the newest one shown
        pieces.Go(.4, .5);
        pieces.pairs.last = 1. / 30;
        pieces.Go(.6, .5);
    }
    Check(had > .8f && pieces.given.back() >= had, "a piece of work that began with both eyes does not count for one");

    Card paused;
    paused.Go(2.5, .5);
    paused.pairs.drawn = false;
    paused.Go(1, .1);
    paused.pairs.drawn = true;
    Around(paused, .5, 2.5);
    Check(paused.given.back() == .8f, "after a menu the seconds of room begin anew");

    Card blind;
    blind.known = false;
    blind.Go(30, .1);
    Check(blind.given.size() == 1, "where Windows does not tell, the share stays");
    blind.known = true;
    blind.Go(2, .1);
    Check(blind.given.size() == 1, "and the seconds of room begin when it does");
}
