#include "core/fists.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "fists: %s\n", why);
    std::exit(1);
}

void Words() {
    Check(core::FistRequest() == "fists" && core::FistRequest(0) == "fists left" && core::FistRequest(1) == "fists right", "the three requests");
    for (const auto side : {std::optional<std::size_t>{}, std::optional<std::size_t>{0}, std::optional<std::size_t>{1}}) {
        const auto order = core::ParseFists(core::FistRequest(side));
        Check(order && order->striking == side, "a request comes back as it was asked");
    }
    for (const char* other : {"", "fist", "fists ", "fists both", "fists left ", "fists status", "fists button", "arms sample"})
        Check(!core::ParseFists(other), "nobody else's words");

    for (const auto reach : {std::optional<bool>{}, std::optional(false), std::optional(true)})
        for (const bool fighting : {false, true}) {
            const auto back = core::ReadFists(core::FistReply({reach, fighting, {3, 41}, 17}));
            Check(back.reachable == reach && back.fighting == fighting && back.touches == std::array{3u, 41u} && back.blows == 17, "a reply survives the trip");
        }
    for (const core::FistReport& report : {core::FistReport{.gaps = {.25f, .8f}}, core::FistReport{.gaps = {std::nullopt, 1.5f}}, core::FistReport{.gaps = {0.f, std::nullopt}}}) {
        const auto back = core::ReadFists(core::FistReply(report));
        for (std::size_t side = 0; side < 2; ++side)
            Check(back.gaps[side].has_value() == report.gaps[side].has_value() && (!back.gaps[side] || std::abs(*back.gaps[side] - *report.gaps[side]) < .006f),
                  "how far each fist is from somebody, or that nobody knows");
    }
    for (const char* gaps : {"", R"(, "gaps": [)", R"(, "gaps": [12)", R"(, "gaps": [12 7, 5])", R"(, "gaps": [1200, 5])", R"(, "gaps": [-3, 5])", R"(, "gaps": [nul, 5])", R"(, "gaps": [null, x])"}) {
        const auto back = core::ReadFists(std::string(R"({"ok": true, "reach": true, "fighting": false, "touches": [1, 2])") + gaps + "}");
        Check(!back.gaps[0], "a broken distance is no distance");
    }
    for (const auto& meets : {std::array<std::optional<unsigned>, 2>{120, {}}, {std::nullopt, 0}, {0, 600}, {}}) {
        const auto back = core::ReadFists(core::FistReply({.touches = {3, 41}, .blows = 17, .gaps = {.25f, .8f}, .meets = meets}));
        Check(back.meets == meets && back.gaps[0] && back.gaps[1] && back.touches == std::array{3u, 41u} && back.blows == 17, "when somebody is at each fist, beside all the rest");
    }
    for (const char* meets : {"", R"(, "meets": [)", R"(, "meets": [12)", R"(, "meets": [12 7, 5])", R"(, "meets": [1000, 5])", R"(, "meets": [-3, 5])", R"(, "meets": [null, x])"})
        Check(!core::ReadFists(std::string(R"({"ok": true, "reach": true, "fighting": false, "touches": [1, 2])") + meets + "}").meets[0], "a broken time is no time");
    for (const char* reply : {"", R"({"ok": true})", R"({"ok": false, "reach": true, "fighting": true, "touches": [1, 1]})",
                              R"({"ok": true, "reach": trueish, "touches": [1])", R"({"ok": true, "reach": tru)", R"({"ok": true, "touches": [-1, 2]})",
                              R"({"ok": true, "touches": [1, x]})"}) {
        const auto report = core::ReadFists(reply);
        Check(!report.reachable && !report.fighting && report.touches == std::array{0u, 0u}, "half a reply says nothing");
    }
}

void Reach() {
    Check(core::InPunchingReach({0, 1.2f, 0}), "somebody in front");
    Check(core::InPunchingReach({.8f, .8f, -.9f}), "to the side of the front, and lower on a slope");
    Check(core::InPunchingReach({0, 2.0f, 0}) && !core::InPunchingReach({0, 2.01f, 0}), "the game's own two metres");
    Check(!core::InPunchingReach({0, -1.2f, 0}), "nobody hits behind the back");
    Check(!core::InPunchingReach({1.5f, 0, 0}), "nor straight to the side");
    Check(core::InPunchingReach({.2f, -.3f, 0}), "somebody pressed against the player has no direction");
    Check(!core::InPunchingReach({0, 1, 1.7f}), "nobody on the ledge above");
    Check(core::InPunchingReach({-.3f, 2.4f, 0}, {std::nullopt, core::Vec3{0, 1.6f, 1.3f}}), "leaning far out of the body the game knows");
    Check(!core::InPunchingReach({-.3f, 2.4f, 0}, {std::nullopt, core::Vec3{0, .5f, 1.3f}}), "but not with the hand at the chest");
    Check(!core::InPunchingReach({0, 1, 1.7f}, {core::Vec3{0, 1, 1.7f}, std::nullopt}), "nor on the ledge above, wherever the hand is");
    Check(!core::InPunchingReach({std::numeric_limits<float>::quiet_NaN(), 1, 0}) &&
              !core::InPunchingReach({0, 1, std::numeric_limits<float>::quiet_NaN()}), "a place that is no place");
}

void Gap() {
    const auto near = [](std::optional<float> gap, float metres) { return gap && std::abs(*gap - metres) < .001f; };
    Check(near(core::FistGap({1, 1, 0}, {.4f, .2f, 1.3f}), 1), "level, whatever the height of the hand");
    Check(near(core::FistGap({-.5f, -.5f, 0}, {-.5f, 0, 1.2f}), .5f), "behind the player as well as in front");
    Check(!core::FistGap({.3f, .3f, 1.7f}, {.3f, .3f, 1.7f}) && !core::FistGap({.3f, .3f, -1.7f}, {.3f, .3f, .5f}), "nobody a floor above or below");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    Check(!core::FistGap({nan, 1, 0}, {0, 0, 1}) && !core::FistGap({0, 1, 0}, {0, nan, 1}) && !core::FistGap({0, 1, nan}, {0, 0, 1}), "a place that is no place");
}

// He runs at somebody, or somebody at him: how long until the man is at the fist.
void Meets() {
    const auto in = [](core::Vec3 to, core::Vec3 comes, int ms) { const auto got = core::MeetsIn(to, comes); return got && std::abs(static_cast<int>(*got) - ms) <= 1; };
    Check(in({0, 1.4f, 0}, {0, -4, 0}, 250), "a metre to go at four metres a second");
    Check(in({0, 1.4f, 1.5f}, {0, -4, 2}, 250), "level, whatever the height");
    Check(in({.39f, 0, 0}, {}, 0) && in({.3f, .2f, 0}, {5, 5, 0}, 0), "whoever is at the fist is there, standing or leaving");
    Check(in({.6f, 1, 0}, {0, -4, 0}, 250), "one who goes past within the arm is there when he is nearest");
    Check(!core::MeetsIn({.95f, 1, 0}, {0, -4, 0}), "not one who goes past farther out");
    Check(!core::MeetsIn({0, 1, 0}, {0, 4, 0}) && !core::MeetsIn({0, 1, 0}, {4, 0, 0}) && !core::MeetsIn({0, 1, 0}, {}), "nor one who leaves, passes by or stands");
    Check(!core::MeetsIn({0, .6f, 0}, {0, -.9f, 0}), "a step is no run");
    Check(core::MeetsIn({0, 2.7f, 0}, {0, -4, 0}).has_value() && !core::MeetsIn({0, 2.9f, 0}, {0, -4, 0}), "nor is anybody who is more than 0.6 s away");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    Check(!core::MeetsIn({nan, 1, 0}, {0, -4, 0}) && !core::MeetsIn({0, 1, 0}, {0, nan, 0}), "a place that is no place");
}

// The player's own list of enemies may forbid a blow only after it has shown that it works.
void Watch() {
    core::EnemyWatch watch;
    Check(!watch.Near({}, false) && !watch.Near(0, false), "an empty list that never showed anybody proves nothing");
    Check(!watch.Near({}, false), "nor does one that cannot be read");
    Check(watch.Near(1, false) == false, "somebody far away");
    Check(watch.Near(2, true) == true, "somebody in reach");
    Check(watch.Near(0, false) == false, "now an empty list means nobody is there");
    Check(!watch.Near({}, false), "a list that went away means nothing again");
}

void Once() {
    core::ThrownFist fist;
    Check(!fist.Side(0) && !fist.Side(1000), "nothing thrown, nothing hits");
    for (const std::size_t side : {0u, 1u}) {
        fist.Throw(1000, side);
        Check(fist.Side(1000) == side && fist.Side(1450) == side && !fist.Side(1451), "the thrown hand hits for 450 ms");
        Check(!fist.Side(999), "never before it was thrown");
        Check(fist.Land(1120) == 120 && !fist.Side(1121), "one punch, one hit");
    }
    fist.Throw(1500, 0);
    fist.Agree(1900);
    Check(fist.Side(2400) == 0u && !fist.Side(2401), "one that the game has taken waits for its animation");
    fist.Throw(1600, 0);
    Check(!fist.Side(2051), "which says nothing of the next one");
    fist.Agree(2051);
    Check(!fist.Side(2051), "nor brings back one that is over");
    fist.Throw(2000, 0);
    fist.Throw(2300, 1);
    Check(fist.Side(2460) == 1u, "the other hand takes over with a time of its own");
}

// A hit that the player took holds him. A punch of that time has its blow as he is free again.
void Crate() {
    for (const std::size_t side : {0u, 1u})
        for (const bool crate : {false, true}) {
            const auto order = core::ParseFists(core::FistRequest(side, crate));
            Check(order && order->striking == side && order->crate == crate, "the request says which hand strikes, and whether with a crate");
        }
    Check(!core::ParseFists("fists crate") && core::ParseFists(core::FistRequest({}, true)) && !core::ParseFists(core::FistRequest())->crate, "a crate has a hand");
}

void Hurt() {
    constexpr auto most = core::ThrownFist::kHurtMs;
    core::ThrownFist fist;
    Check(!fist.Hurt(1000, most), "no punch, nothing waits");
    const auto held = [&](std::uint64_t from, std::uint64_t until, std::uint64_t most = core::ThrownFist::kHurtMs) {
        fist.Throw(1000, 1);
        for (auto now = from; now <= until; now += 10) fist.Hurt(now, most);
    };
    held(1000, 1600);
    Check(fist.Side(1850) == 1u && !fist.Side(1851), "it waits for the end of that and a little longer");
    fist.Agree(1700);
    fist.Alone();
    Check(fist.Side(2150) == 1u && !fist.Side(2151), "and has its time from the blow that it gets then");
    held(1000, 1540);
    Check(fist.Side(1600) == 1u, "the second hit of S016 let go of him so soon after the throw that the punch counts");
    fist.Alone();
    Check(!fist.Side(1600), "but not with nobody near any more");
    held(1000, 1610);
    Check(!fist.Side(1610), "a hit that holds him longer has no punch wait for it");
    held(1000, 1190);
    Check(!fist.Side(1610) && fist.Side(1440) == 1u, "nor as long as the first one of that session did");
    held(1000, 1190, 0);
    Check(fist.Side(1450) == 1u && !fist.Side(1451), "none waits when that is switched off");
    held(1000, 1050);
    Check(fist.Side(1450) == 1u && !fist.Side(1451), "never less than one without a hit");
    fist.Throw(1000, 1, true, 1700);
    Check(fist.Side(1900) == 1u && !fist.Side(1901), "nor does one that has waited its turn");
    fist.Throw(1000, 1, true, 2100);
    Check(fist.Side(2100) == 1u && !fist.Side(2101), "which keeps the wait that it had");
    held(1460, 1600);
    Check(!fist.Side(1600), "a hit that comes once the punch is over changes nothing");
    fist.Throw(1000, 1);
    fist.Agree(1100);
    Check(!fist.Hurt(1200, most) && fist.Side(1900) == 1u && !fist.Side(1901), "nor one that comes into its blow");
    core::FistReport report;
    Check(!core::ReadFists(core::FistReply(report)).hurt, "a reply without it");
    report.hurt = 600, report.blows = 7;
    const auto heard = core::ReadFists(core::FistReply(report));
    Check(heard.hurt == 600 && heard.blows == 7, "the headset's side hears of it, and how long a punch waits");
}

void Thirds() {
    core::PunchRow row;
    const auto thirds = [&](std::initializer_list<std::pair<std::uint64_t, std::size_t>> punches) {
        row.Forget();
        int count = 0;
        for (const auto& [at, side] : punches) count += row.Throw(at, side);
        return count;
    };
    Check(thirds({{1000, 0}, {1600, 1}, {2200, 0}}) == 1 && thirds({{1000, 1}, {1600, 0}, {2200, 0}}) == 1, "the third of left, right and any other, either way");
    Check(!thirds({{1000, 0}, {1600, 0}, {2200, 0}}) && thirds({{1000, 0}, {1600, 0}, {2200, 1}, {2800, 0}}) == 1, "the first two are of different hands");
    Check(!thirds({{1000, 0}, {2600, 1}, {3200, 0}}) && !thirds({{1000, 0}, {1600, 1}, {3200, 0}}), "none after a pause");
    Check(thirds({{1000, 0}, {1600, 1}, {2200, 0}, {2800, 1}, {3400, 0}}) == 1 && row.Throw(4000, 1), "after it the count begins again");
    row.Wait();
    Check(row.Throw(4600, 1), "one that could not be it leaves that to the next");
}

}  // namespace

int main() {
    Words();
    Crate();
    Reach();
    Gap();
    Meets();
    Watch();
    Once();
    Hurt();
    Thirds();
}
