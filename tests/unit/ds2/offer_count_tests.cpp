// What a session writes down of the game's offers: how often, for how long, and how the button is wanted.
#include "ds2/offer_count.h"

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "offer count: %s\n", why.c_str());
    std::exit(1);
}

constexpr std::size_t kVehicle = 0, kSite = 1, kCollect = 7;  // places in decima::kInputFunctions

struct Session {
    const int player = 0;
    ds2::OfferCount count;
    std::optional<decima::MechanicsOffers> game = decima::MechanicsOffers{{}, 1};
    std::uint64_t now = 100000;
    int looks = 0;

    void Offer(std::size_t place, unsigned ticket, bool hold = false, bool disabled = false) {
        game->selected[place] = decima::SelectedInput{decima::kInputFunctions[place].function, 5, ticket, hold, !hold, disabled, 1};
    }
    // `step` after `step`, as the pictures of the headset come.
    void For(unsigned total, unsigned step = 10, bool world = true) {
        for (unsigned t = 0; t < total; t += step) {
            now += step;
            count.Follow(world ? &player : nullptr, now, [&](const void*) { return ++looks, game; });
        }
    }
};

void Counts() {
    Session s;
    s.For(1000);
    Check(s.looks == 25, "it looks 25 times a second, not with every picture");
    Check(s.count.Json() == R"({"looks": 25, "missed": 0, "rows": []})", "nothing offered is nothing written: " + s.count.Json());
    s.Offer(kVehicle, 7);
    s.For(1000);
    s.game->selected[kVehicle].reset();
    s.For(1000);
    s.Offer(kVehicle, 8);
    s.Offer(kSite, 3, true, true);
    s.For(400);
    Check(s.count.Json() == R"({"looks": 85, "missed": 0, "rows": [[168, 116, 2, 2, 1320, 1320, 0, 0], [191, 116, 1, 1, 360, 0, 360, 360]]})",
          "two vehicles for a tap, and a place that wanted a hold and refused it: " + s.count.Json());
    s.count.Reset();
    Check(s.count.Json() == R"({"looks": 0, "missed": 0, "rows": []})", "a new session starts without them");
}

void StandingOffer() {
    Session s;
    s.Offer(kCollect, 1);
    s.For(400);
    Check(s.count.collects(), "there is something to collect");
    const auto whole = s.game;
    s.game.reset();
    s.For(120);
    Check(!s.count.collects(), "a look that misses offers nothing to a hand");
    s.game = whole;
    s.For(400);
    Check(s.count.collects() && s.count.Json() == R"({"looks": 23, "missed": 3, "rows": [[179, 115, 1, 1, 880, 880, 0, 0]]})",
          "and is still the same offer for the count: " + s.count.Json());
    s.Offer(kCollect, 2);
    s.For(400);
    Check(s.count.Json().find("[179, 115, 1, 2, 1280, 1280, 0, 0]") != std::string::npos, "the next one follows at once, with a ticket of its own: " + s.count.Json());
    s.For(1000, 10, false);
    Check(!s.count.collects() && s.looks == 33, "a menu has nothing to collect, and the game is not asked");
}

}  // namespace

int main() {
    Counts();
    StandingOffer();
    std::puts("offer count: ok");
}
