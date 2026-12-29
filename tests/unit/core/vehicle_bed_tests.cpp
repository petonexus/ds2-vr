// A hand at the bed of a truck: where it is at it, when a box in it would be loaded, when an empty one opens the list, and the count
// of the pieces on both sides of a move.
#include "core/vehicle_bed.h"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <optional>

#include "core/load_count.h"

namespace {

const char* g_case = "";
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "vehicle bed: %s: %s\n", g_case, why);
    std::exit(1);
}

using core::Vec3;
using Step = core::BedListHand::Step;
constexpr core::BedBox kBed{{-.8f, -2, 1}, {.8f, 0, 1}};
constexpr Vec3 kAtSide{1.0f, -1, 1.4f}, kAway{1.9f, -1, 1.2f};

void Zones() {
    g_case = "zones";
    core::BedPlaces places;
    Check(!places.box(), "no place makes no bed");
    for (const Vec3 at : {Vec3{-.8f, -2, 1}, Vec3{.8f, 0, 1}, Vec3{0, -1, 1}}) places.Add(at);
    const auto bed = places.box();
    Check(bed && bed->low.x == -.8f && bed->high.y == 0 && bed->low.z == 1, "it spans its places");
    places.Add({std::numeric_limits<float>::quiet_NaN(), 0, 0});
    Check(places.box().has_value() && places.box()->high.x == .8f, "a place that is no number changes nothing");
    places.Add({0, 9, 1});
    Check(!places.box(), "places 9 m apart are no bed");

    Check(core::AtBed(kBed, {0, -1, 1.3f}, false), "over the bed");
    Check(core::AtBed(kBed, {1.1f, -1, 1.3f}, false) && !core::AtBed(kBed, {1.2f, -1, 1.3f}, false), "30 cm beside it, but not 40");
    Check(core::AtBed(kBed, {1.2f, -1, 1.3f}, true), "a hand that was at it is so a little farther out");
    Check(!core::AtBed(kBed, {1.0f, .4f, 1.3f}, true), "the door is ahead of it, also for a hand that comes from the bed");
    Check(core::AtBed(kBed, {0, -2.3f, 1.3f}, false), "and behind it, where he stands to load");
    Check(!core::AtBed(kBed, {1, -1, .3f}, false), "a box on the ground beside the wheel is not at it");
    Check(core::FromBed(kBed, {0, -1, 1}) == 0 && core::FromBed(kBed, {1.8f, -1, 1}) > .99f, "how far");
}

void Loads() {
    g_case = "loads";
    core::BedLoad load;
    std::uint64_t now = 1000;
    const auto feel = [&](int ms, bool at, bool fits, bool arm) {
        bool loads = false;
        for (int i = 0; i < ms; i += 10) loads = load.Feel(now += 10, at, fits, arm);
        return loads;
    };
    Check(!feel(500, true, false, false) && !load.TakePulse(), "no promise without room");
    Check(!feel(100, true, true, false), "not at the first touch");
    Check(feel(60, true, true, false) && load.TakePulse(), "after a moment the hand feels it");
    Check(feel(500, true, true, false) && !load.TakePulse(), "once");
    Check(!feel(10, false, true, false), "away from the bed it goes down");
    feel(200, true, true, false);
    load.TakePulse();
    Check(!feel(200, true, true, true) && !load.TakePulse(), "an arm that the hand felt after the bed gets the box");
    Check(feel(20, true, true, false) && load.TakePulse(), "and the bed again once the arm does not");
    load.Reset();
    feel(50, false, true, true);
    Check(feel(200, true, true, true) && load.TakePulse(), "a bed that the hand felt after the arm gets it");
}

void Reaches() {
    g_case = "reaches";
    core::BedReach reach;
    std::uint64_t now = 1000;
    const auto feel = [&](int ms, std::optional<Vec3> palm, bool empty) {
        for (int i = 0; i < ms; i += 10) reach.Feel(now += 10, palm, kBed, empty);
    };
    feel(500, kAtSide, true);
    Check(reach.at() && reach.keeps() && !reach.rested(), "a hand that was there from the start opens no list, but gets him in nowhere");
    feel(100, kAway, true);
    Check(!reach.at() && !reach.keeps(), "away");
    feel(200, kAtSide, true);
    Check(!reach.rested(), "it has to rest");
    feel(300, kAtSide, true);
    Check(reach.rested(), "then it asks for the list");
    feel(100, kAway, true);
    Vec3 passing = kAtSide;
    for (int i = 0; i < 60; ++i) passing.y += i < 30 ? .012f : -.012f, reach.Feel(now += 10, passing, kBed, true);
    Check(reach.at() && !reach.rested(), "a hand that goes along the bed does not");
    feel(100, kAway, false);
    feel(600, kAtSide, false);
    Check(!reach.rested(), "nor one with a box");
    feel(10, kAtSide, true);
    reach.Loaded(kAtSide);
    feel(600, kAtSide, true);
    Check(!reach.rested() && reach.keeps(), "nor one that has just put its box there, and its grip gets him in nowhere");
    feel(50, Vec3{1.26f, -1, 1.4f}, true);
    Check(!reach.at() && reach.keeps(), "26 cm from there it may still mean the box");
    feel(50, kAway, true);
    Check(!reach.keeps(), "farther out it does not");
    feel(600, kAtSide, true);
    Check(reach.rested(), "and coming back it asks for the list");
    feel(10, std::nullopt, true);
    Check(!reach.at() && !reach.rested(), "a hand that nobody sees is nowhere");
}

void Lists() {
    g_case = "lists";
    core::BedListHand hand;
    std::uint64_t now = 1000;
    Check(hand.Follow(now += 10, false, true, 0, 0, true) == Step::None, "it has to rest");
    Check(hand.Follow(now += 10, true, true, .8f, 0, true) == Step::None, "with an open hand");
    Check(hand.Follow(now += 10, true, true, 0, 0, false) == Step::None, "while nothing else has it");
    Check(hand.Follow(now += 10, true, true, 0, 0, true) == Step::Opens && hand.open(), "opens");
    Check(hand.Follow(now += 10, true, true, .8f, 0, true) == Step::Takes, "the grip takes");
    Check(hand.Follow(now += 10, true, true, .9f, 0, true) == Step::None && hand.open(), "once for each closing");
    hand.Follow(now += 10, true, true, 0, 0, true);
    Check(hand.Follow(now += 10, true, true, .8f, 0, true) == Step::Takes, "and again after it opened");
    Check(hand.Follow(now += 200, false, false, .8f, 0, true) == Step::None && hand.open(), "a moment away is no end");
    Check(hand.Follow(now += 100, false, false, .8f, 0, true) == Step::Closes && !hand.open(), "a hand that leaves closes it");
    hand.Follow(now += 10, true, true, 0, 0, true);
    hand.Took();
    Check(!hand.open(), "and so does the piece in the hand");
}

void Counts() {
    g_case = "counts";
    const core::LoadCount before{{1, 2}, {7}, {4, 5}};
    Check(core::OnlyMoved(before, {{7, 2, 1}, {}, {5, 4}}, 7, true), "loaded, in whatever order the game lays them out");
    Check(core::OnlyMoved({{1, 2}, {}, {4}}, {{1}, {2}, {4}}, 2, false), "taken off");
    Check(!core::OnlyMoved(before, {{1, 7}, {}, {4, 5}}, 7, true), "another piece lost");
    Check(!core::OnlyMoved(before, {{1, 2, 7, 7}, {}, {4, 5}}, 7, true), "doubled on the vehicle");
    Check(!core::OnlyMoved(before, {{1, 2, 7}, {7}, {4, 5}}, 7, true), "in both places");
    Check(!core::OnlyMoved(before, {{1, 2}, {}, {4, 5}}, 7, true), "gone from the hand and not arrived");
    Check(!core::OnlyMoved(before, {{1, 2, 7}, {}, {4}}, 7, true), "one lost from his back");
    Check(!core::OnlyMoved(before, before, 7, true) && core::NothingMoved(before, {{2, 1}, {7}, {5, 4}}), "nothing moved");
    Check(!core::OnlyMoved(before, {{1, 2}, {}, {4, 5}}, 9, true), "a piece that was not in the hand");
}

}  // namespace

int main() {
    Zones();
    Loads();
    Reaches();
    Lists();
    Counts();
    return 0;
}
