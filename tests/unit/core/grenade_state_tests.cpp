// The states of the game's own throw, the velocity kept for it, and the trace that the session report shows.
#include "core/fit.h"
#include "core/grenade_state.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <utility>

namespace {

void Check(bool ok, std::string_view why) {
    if (ok) return;
    std::fprintf(stderr, "grenade state: %.*s\n", static_cast<int>(why.size()), why.data());
    std::exit(1);
}

using core::HandThrow;
using core::HiddenArc;
constexpr HandThrow::Owner kMine{1, 2};

void AThrowKeepsTheGrenadeInTheHand() {
    for (const int state : {2, 3, 4, 5, 6}) Check(core::GrenadeInHand(static_cast<std::uint8_t>(state)), "ready, aiming and throwing");
    for (const int state : {0, 1, 7, 8, 9, 10, 255}) Check(!core::GrenadeInHand(static_cast<std::uint8_t>(state)), "no grenade to aim");
    Check(core::GrenadeThrowing(5) && core::GrenadeThrowing(6) && !core::GrenadeThrowing(4) && !core::GrenadeThrowing(3), "throwing");
    Check(!core::GunCanShoot(5), "a gun that charges is still not a gun that can shoot");
}

// His session of 22 December 2026: an ordinary throw went 4, 5, 6, 0, 2, and the last one 4, 5, 6, 2 with nothing in the hand
// for the next 40 seconds. The counts are those that the game kept through a throw in simulator run S018.
void TheLastOneLeavesAnEmptyHand() {
    struct Moment { std::uint8_t state; std::uint32_t loaded, reserve; };
    core::LastGrenade hand;
    std::uint64_t now = 1000;
    // Looks 11 ms apart, for that long. Whether any of them found the hand empty.
    const auto stays = [&](Moment m, int ms) {
        bool spent = false;
        for (const auto end = now + ms; now < end; now += 11) spent |= hand.Spent(now, 7, m.state, m.loaded, m.reserve, true);
        return spent;
    };
    for (const auto& m : {Moment{4, 1, 3}, Moment{5, 1, 3}, Moment{6, 1, 3}, Moment{6, 0, 3}, Moment{2, 0, 3}, Moment{2, 1, 2}})
        Check(!stays(m, 500), "a grenade that another one follows leaves no empty hand");
    for (const auto& m : {Moment{4, 1, 0}, Moment{5, 1, 0}, Moment{6, 1, 0}, Moment{6, 0, 0}})
        Check(!stays(m, 500), "the last one is there until its throw is over");
    Check(stays({2, 0, 0}, 200) && stays({4, 0, 0}, 30), "and after it the hand is empty, whatever the game calls it");
    Check(!stays({2, 1, 0}, 200), "until he gets more");
    Check(hand.empty_looks() == 0, "no look was wrong");
}

// The count can be none while the game draws a grenade or puts the next one in the hand. That is no empty hand.
void AnEmptyCountAloneIsNoEmptyHand() {
    core::LastGrenade hand;
    Check(!hand.Spent(1000, 7, 2, 0, 0, true) && !hand.Spent(3000, 7, 2, 0, 0, true), "a grenade that nobody has thrown is not gone");
    Check(hand.empty_looks() == 1, "and that is counted once");
    hand.Spent(3100, 7, 6, 1, 1, true);
    Check(!hand.Spent(3200, 7, 2, 0, 0, true) && !hand.Spent(3300, 7, 2, 0, 0, true) && !hand.Spent(3340, 7, 2, 1, 0, true),
          "nor the next one on its way into the hand");
    hand.Spent(4000, 7, 6, 1, 0, true);
    Check(!hand.Spent(4100, 9, 2, 0, 0, true) && !hand.Spent(5000, 9, 2, 0, 0, true), "nor another weapon that was not thrown from");
}

// His session of 23 December 2026: he threw the only grenade of one model at 16:35 and the five of another by 18:30, and at 18:43
// chose the first in the wheel. It went 2, 4, 2, 4, 2 like a full one, and the pull of the trigger at 18:45 threw nothing.
void OneThatComesEmptyIsNoGrenade() {
    core::LastGrenade hand;
    std::uint64_t now = 1000;
    const auto spent = [&](std::uintptr_t weapon, std::uint8_t state, std::uint32_t loaded, bool kept, int ms) {
        bool all = true, any = false;
        for (const auto end = now + ms; now < end; now += 11) {
            const bool is = hand.Spent(now, weapon, state, loaded, 0, kept);
            all &= is, any |= is;
        }
        return std::pair{all, any};
    };
    spent(7, 6, 1, true, 300);  // the throw of the first
    spent(7, 2, 0, false, 200);
    spent(9, 6, 1, true, 300);  // and of the last one of the other
    spent(9, 2, 0, false, 200);
    Check(!spent(7, 2, 0, false, 140).second, "a first look says nothing yet");
    spent(7, 2, 0, false, 30);
    Check(spent(7, 2, 0, false, 900).first && spent(7, 4, 0, false, 800).first && spent(7, 2, 0, false, 700).first,
          "chosen again with none left, the hand is empty without a throw");
    Check(!spent(7, 2, 1, true, 300).second, "until he finds more of them");
    core::LastGrenade drawn;
    Check(!drawn.Spent(100, 7, 2, 0, 0, true) && !drawn.Spent(400, 7, 2, 0, 0, true) && !drawn.Spent(411, 7, 2, 1, 3, true),
          "one that the game still fills from what it keeps is a grenade");
    Check(hand.empty_looks() == 0 && drawn.empty_looks() == 1, "only that one is an odd look");
}

void TheOpeningOwnsItsVelocity() {
    HandThrow hand;
    hand.Give(kMine, 1000, {{1, 2, 3}, {}});
    hand.Give(kMine, 1000, {{-1, 2, -3}, core::Vec3{9, 9, 9}, 1040});  // the player turned on the way to the native release
    Check(hand.Waiting(kMine, 1000) && hand.Waiting(kMine, 2200) && !hand.Waiting(kMine, 2201), "kept for 1.2 s after the opening");
    Check(!hand.Waiting(kMine, 999), "a clock that went back has no throw");
    const auto thrown = hand.Take(kMine, 1500);  // the native release of the simulator came 0.4 to 0.5 s later
    Check(thrown && thrown->velocity.x == 1 && thrown->velocity.z == 3, "the direction at the opening");
    Check(!hand.Take(kMine, 1501), "once");
    hand.Give(kMine, 1000, {{1, 2, 3}, {}});  // the packets go on carrying it until it expires
    Check(!hand.Waiting(kMine, 1520), "a thrown opening does not come back");
    hand.Give(kMine, 1600, {{4, 5, 6}, core::Vec3{.2f, .1f, -.5f}, 1610});
    hand.Give(kMine, 1600, {{4, 5, 6}, core::Vec3{.3f, .4f, -.1f}, 1650});  // the hand has gone on
    const auto next = hand.Take(kMine, 1700);
    Check(next->velocity.x == 4, "the next one does");
    Check(next->from && next->from->x == .2f && next->at == 1610, "from the first place that was seen of the open hand");
}

// Fourteen throws of 23 December 2026: 10 to 13.2 m/s, and 78 to 125 ms from the opening to the grenade.
void TheStartIsOnItsWay() {
    using core::FlownSince, core::Length;
    Check(!Length(FlownSince({0, 5, -9}, 0)), "a grenade that leaves at once leaves from the hand");
    const auto soft = FlownSince({0, 0, -2}, 60);
    Check(std::abs(soft.z + .12f) < .001f && !soft.x && !soft.y, "a soft one is as far as it flew meanwhile");
    for (const std::uint64_t ms : {47, 78, 125, 1200}) {
        const auto way = FlownSince({3, 5, -9}, ms);
        Check(Length(way) <= .3001f && way.z < 0 && std::abs(way.x / way.z + 3.f / 9) < .001f, "a firm one is ahead on its line, within reach of the hand");
    }
}

void AnotherOwnerTakesNothing() {
    HandThrow hand;
    hand.Give(kMine, 1000, {{1, 2, 3}, {}});
    Check(!hand.Take({1, 3}, 1100) && !hand.Take({9, 2}, 1100), "another weapon or player");
    hand.Give({1, 3}, 1100, {{7, 0, 0}, {}});
    Check(!hand.Waiting(kMine, 1150) && hand.Take({1, 3}, 1150)->velocity.x == 7, "the newest owner alone");
    hand.Give(kMine, 1200, {{1, 2, 3}, {}});
    hand.Clear();
    Check(!hand.Take(kMine, 1210), "cleared");
}

void TheTraceKeepsChanges() {
    core::GrenadeTrace trace;
    trace.See(5, 0);
    Check(trace.Text() == "[]", "nothing before the first grenade");
    for (std::uint64_t t = 10; t < 20; ++t) trace.See(t, 2);
    trace.See(20, 4);
    trace.See(21, 5);
    trace.See(22, 0);
    trace.See(23, 0);
    Check(trace.Text() == "[[10,2],[20,4],[21,5],[22,0]]", trace.Text());
    for (std::uint64_t t = 100; t < 130; ++t) trace.See(t, t % 2 ? 4 : 2);
    const auto text = trace.Text();
    Check(text.starts_with("[[106,2],[107,4]") && text.ends_with("[129,4]]"), text);
}

}  // namespace

// Metres to the landing on flat ground, let go 1.6 m above it.
float Lands(float speed, float up_degrees) {
    const float up = speed * std::sin(up_degrees / 57.29578f), flat = speed * std::cos(up_degrees / 57.29578f);
    return flat * (up + std::sqrt(up * up + 2 * 9.81f * 1.6f)) / 9.81f;
}

void AHandThrowGoesSomewhere() {
    const auto near = [](float a, float b) { return std::abs(a - b) < .05f; };
    const float standard = core::RangeOf(core::FitKey::ThrowStrength).standard / 100, most = core::RangeOf(core::FitKey::ThrowStrength).most / 100;
    for (const float strength : {1.f, standard, most}) {
        Check(near(core::ThrownSpeed(20, strength), core::kGameThrowSpeed), "nothing goes further than the game's own throw");
        Check(near(core::ThrownSpeed(4, strength), 2 * core::ThrownSpeed(2, strength)), "short of it the arm decides, in proportion");
        Check(near(core::ThrownSpeed(2, strength), 2 * strength), "and the strength that he chose");
    }
    // His slowest firm swing was 5.7 m/s, and at the first strength of 2.7 every throw went as far as it can. At 2.1, which he found good
    // on 23 December 2026, a fifth of the way is still left.
    Check(core::ThrownSpeed(5.71f, standard) < .8f * core::kGameThrowSpeed && near(core::ThrownSpeed(5.71f, 2.7f), core::kGameThrowSpeed),
          "a firm swing leaves room for a harder one");
    // A throw leaves the hand 10 to 30 degrees up.
    for (const float up : {10.f, 20.f, 30.f}) {
        Check(Lands(core::ThrownSpeed(2, standard), up) > 2 && Lands(core::ThrownSpeed(2.5f, standard), up) < 4.5f, "a soft toss lands a few steps ahead");
        Check(Lands(core::ThrownSpeed(5.71f, standard), up) > 7, "and a firm throw clear of the feet");
    }
    const auto v = core::ThrownVelocity({0, 3.6f, -4.8f}, 3);
    Check(near(v.y / core::Length(v), .6f) && near(v.z / core::Length(v), -.8f) && near(core::Length(v), core::kGameThrowSpeed),
          "along the hand");
    Check(core::Length(core::ThrownVelocity({}, 1.8f)) == 0, "a still hand gives nothing");
}

core::Quat Look(float left, float up) {  // degrees
    const float a = left / 114.59156f, b = up / 114.59156f;
    return core::Multiply({0, std::sin(a), 0, std::cos(a)}, {std::sin(b), 0, 0, std::cos(b)});
}

// The heading of a stroke `aside` degrees to the right of the look comes out this far to the right of it.
float Drawn(float aside, float look_left, float look_up, float lift) {
    const float way = (aside - look_left) / 57.29578f;
    const core::Vec3 hand{5 * std::sin(way), lift, -5 * std::cos(way)};
    const auto thrown = core::TowardsLook(hand, Look(look_left, look_up));
    Check(std::abs(thrown.y - lift) < .001f && std::abs(core::Length(thrown) - core::Length(hand)) < .001f, "height and speed stay the arm's");
    return std::remainder(std::atan2(thrown.x, -thrown.z) * 57.29578f + look_left, 360.f);
}

void TheLookDrawsTheHeading() {
    for (const float left : {0.f, 90.f, 179.f, -130.f}) for (const float up : {0.f, 17.f, -60.f}) for (const float lift : {-1.f, 0.f, 3.f}) {
        const auto drawn = [&](float aside) { return Drawn(aside, left, up, lift); };
        for (const float aside : {-45.f, -27.f, -5.f, 0.f, 13.f, 45.f})
            Check(std::abs(drawn(aside) - aside * (1 - core::kLookShare)) < .05f, "up to 45 degrees the look has its share");
        for (const float aside : {-170.f, -120.f, -90.f, 90.f, 135.f})
            Check(std::abs(drawn(aside) - aside) < .05f, "a throw to the side or behind is the arm's");
        for (float aside = -178; aside < 178; aside += .5f) {
            const float step = drawn(aside + .5f) - drawn(aside);
            Check(step > .2f && step < .8f, "half a degree of the arm never makes a jump");
        }
    }
    const core::Vec3 hand{1, 2, -3};
    for (const float up : {90.f, -90.f}) Check(core::Length(core::TowardsLook(hand, Look(0, up)) - hand) == 0, "a look straight up or down has no heading");
    Check(core::TowardsLook({0, 4, 0}, Look(30, 0)).y == 4, "nor has a throw straight up");
}

void ARefusedAimSaysWhere() {
    core::AimRefusals aim;
    Check(aim.Text() == "null", "nothing refused yet");
    aim.See(100, {10, -5, false}, {60, 45});
    Check(aim.Text() == "null", "an aim inside the limits is no refusal");
    for (const std::uint64_t now : {132, 164, 196}) aim.See(now, {-71.25f, 12, true}, {60, 45});
    Check(aim.Text() == R"({"count":1,"tick":196,"yaw":-71.2,"pitch":12.0,"yaw_limit":60.0,"pitch_limit":45.0})", aim.Text());
    aim.See(228, {-50, 12, false}, {60, 45});
    aim.See(260, {3, 50, true}, {60, 45});
    Check(aim.Text() == R"({"count":2,"tick":260,"yaw":3.0,"pitch":50.0,"yaw_limit":60.0,"pitch_limit":45.0})", aim.Text());
}

// Session of 22 December 2026: he aimed at 26:12 and 26:17 with the mode off, switched it on, and saw the arc at 40:47.
void TheArcStaysAwayFromTheHand() {
    for (const std::uint64_t frame : {8, 14, 33}) {
        HiddenArc arc;
        std::uint64_t now = 1000;
        for (int i = 0; i != 100; ++i) Check(!arc.Skips(now += frame, true, false), "with the mode off the game draws its arc");
        for (int i = 0; i != 10; ++i) Check(!arc.Skips(now += frame, true, true), "an arc on show is the game's to hide");
        Check(!arc.Skips(now += frame, false, true), "which it does as the aim ends");
        Check(arc.Skips(now += frame, true, true), "and the next aim shows none");
        for (int i = 0; i != 100; ++i) arc.Skips(now += frame, true, false);
        now += 865'000;  // the grenade went away in the aim, and no update came
        for (int i = 0; i != 100; ++i) Check(arc.Skips(now += frame, true, true), "nor does an aim long after the last arc");
        Check(!arc.Skips(now += frame, false, true) && !arc.Skips(now += frame, true, false), "with the mode off it is back");
    }
}

int main() {
    TheArcStaysAwayFromTheHand();
    AHandThrowGoesSomewhere();
    TheLookDrawsTheHeading();
    ARefusedAimSaysWhere();
    AThrowKeepsTheGrenadeInTheHand();
    TheLastOneLeavesAnEmptyHand();
    AnEmptyCountAloneIsNoEmptyHand();
    OneThatComesEmptyIsNoGrenade();
    TheOpeningOwnsItsVelocity();
    TheStartIsOnItsWay();
    AnotherOwnerTakesNothing();
    TheTraceKeepsChanges();
}
