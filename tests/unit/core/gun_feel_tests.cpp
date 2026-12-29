// A gun felt through the controllers. A shot kicks the hand that holds it, a trigger on an empty gun clicks, and a reload
// ticks as the magazine goes out and in. Where the game does not say enough, nothing is felt: a wrong tick is worse than none.
#include "core/gun_feel.h"
#include "core/gun_events.h"

#include <array>
#include <cstdio>
#include <cstdlib>

namespace {

using core::GunFeel;
using core::GunSample;
using Ticks = std::array<core::Tick, 2>;

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "gun feel: %s\n", what);
    std::exit(1);
}

// The states of the attack plugin that the tests name.
constexpr std::uint8_t kNone = 0, kDrawing = 1, kReady = 2, kFiring = 3, kAiming = 4, kCharging = 5, kAimFiring = 6, kGuard = 7,
                       kReload = 8, kPutAway = 9, kHurt = 10;

// Rounds loaded.
constexpr std::uint16_t kEmpty = 0, kOneRound = 1;

constexpr core::Tick kNoTick{};
constexpr Ticks kQuiet{};
Ticks LeftOnly(core::Tick tick) { return {tick, kNoTick}; }
Ticks RightOnly(core::Tick tick) { return {kNoTick, tick}; }

GunSample Sample(std::uint8_t state, std::uint32_t shots = 0) {
    GunSample sample;
    sample.state = state;
    sample.shots = shots;
    return sample;
}

// A gun that has been seen once, ready in the right hand with `shots` made so far.
GunFeel Seen(std::uint32_t shots = 0, std::uint8_t state = kReady) {
    GunFeel feel;
    feel.Next(Sample(state, shots));
    return feel;
}

void TestHistory() {
    core::GunEvents events;
    Check(events.Changed(0) && events.Text() == R"({"count": 0, "recent": []})", "no invented input sample");
    events.Push(5000000000ULL, 0);
    Check(!events.Changed(0) && events.Changed(2), "a steady grip adds no new transitions");
    events.Push(5000000000ULL, 2);
    events.Push(5000000000ULL, 2);
    Check(events.Text() == R"({"count": 3, "recent": [[5000000000,0],[5000000000,2],[5000000000,2]]})",
          "two projectiles in the same clock tick keep their separate sequence numbers");
    for (unsigned i = 0; i < core::GunEvents::kCapacity; ++i) events.Push(6000 + i, i);
    const auto log = events.Text();
    Check(events.count() == 67 && log.starts_with(R"({"count": 67, "recent": [[6000,0],[6001,1])") &&
          log.ends_with("[6063,63]]}") && log.find("5000000000") == std::string::npos,
          "wrap keeps the newest 64 entries in chronological order with the full count");
    events = {};
    Check(events.Changed(63) && !events.count(), "a session restart keeps no previous grip or shot");
}

void TestShots() {
    GunFeel feel;
    Check(feel.Next(Sample(kReady, 7)) == kQuiet, "the first sample is a baseline: a gun with shots behind it has not just shot");
    Check(feel.Next(Sample(kReady, 7)) == kQuiet, "no new shot, no tick");
    Check(feel.Next(Sample(kReady, 8)) == RightOnly(core::kShot), "a shot kicks the hand that holds the gun");
    Check(feel.Next(Sample(kReady, 8)) == kQuiet, "and once");
    Check(feel.Next(Sample(kFiring, 11)) == RightOnly(core::kShot), "three shots in a frame are one tick, not a stronger one");

    GunFeel left = Seen(2);
    GunSample shot = Sample(kReady, 3);
    shot.hand = 0;
    Check(left.Next(shot) == LeftOnly(core::kShot), "the left hand, when it holds the gun");
    shot.shots = 4;
    shot.hand = 7;
    Check(left.Next(shot) == RightOnly(core::kShot), "a hand that is not the left one is the right one");
}

void TestTwoHands() {
    GunFeel feel = Seen(5);
    GunSample shot = Sample(kAiming, 6);
    shot.both_hands = true;
    Check(feel.Next(shot) == Ticks{core::kShotSupport, core::kShot}, "the other hand feels a lighter one of its own");
    Check(core::kShotSupport.amplitude < core::kShot.amplitude, "the hand that holds the gun feels more");
    shot.shots = 6;
    Check(feel.Next(shot) == kQuiet, "a gun held with both hands is still quiet between shots");

    shot.hand = 0;
    shot.shots = 7;
    Check(feel.Next(shot) == Ticks{core::kShot, core::kShotSupport}, "with the gun in the left hand the right one supports it");

    shot.both_hands = false;
    shot.shots = 8;
    Check(feel.Next(shot) == LeftOnly(core::kShot), "a gun held with one hand leaves the other alone");
}

void TestBaseline() {
    GunFeel feel = Seen(10);
    Check(feel.Next(Sample(kReady, 2)) == kQuiet, "a count that fell is another gun, or a new one: no tick");
    Check(feel.Next(Sample(kReady, 3)) == RightOnly(core::kShot), "and the next shot is judged from the lower count");

    GunFeel holstered = Seen(3);
    Check(holstered.Next(Sample(kNone, 9)) == kQuiet, "a gun that is not drawn is never felt, whatever its count does");
    Check(holstered.Next(Sample(kDrawing, 9)) == kQuiet, "and drawn again it starts from the count it has");
    Check(holstered.Next(Sample(kReady, 9)) == kQuiet && holstered.Next(Sample(kReady, 10)) == RightOnly(core::kShot),
          "so only the shots after that are felt");
}

void TestReload() {
    for (std::uint8_t from = 0; from <= kHurt; ++from) {
        if (from == kReload) continue;
        GunFeel feel = Seen(0, from);
        Check(feel.Next(Sample(kReload)) == RightOnly(core::kMagazineOut),
              "a reload begun from any other state takes the magazine out");
    }
    GunFeel feel = Seen();
    feel.Next(Sample(kReload));
    Check(feel.Next(Sample(kReload)) == kQuiet, "and the magazine does not come out again while it is reloading");
    Check(feel.Next(Sample(kReady)) == RightOnly(core::kMagazineIn), "a reload that ends with the gun in the hand puts one in");
    Check(feel.Next(Sample(kReady)) == kQuiet, "once");

    for (std::uint8_t to = 1; to <= kGuard; ++to) {
        GunFeel done = Seen(0, kReload);
        Check(done.Next(Sample(to)) == RightOnly(core::kMagazineIn),
              "a reload that ends in any state of a gun in hand puts one in");
    }
    for (const std::uint8_t to : {kNone, kPutAway, kHurt}) {
        GunFeel interrupted = Seen(0, kReload);
        Check(interrupted.Next(Sample(to)) == kQuiet, "a reload cut short by putting away, a hit or no gun puts nothing in");
        Check(interrupted.Next(Sample(kDrawing)) == kQuiet, "nor does the gun drawn again afterwards");
    }

    GunFeel first;
    Check(first.Next(Sample(kReload)) == kQuiet, "a reload seen from its middle has no begin to tick");
    Check(first.Next(Sample(kReady)) == RightOnly(core::kMagazineIn), "but its end is felt");

    GunFeel left = Seen();
    GunSample reload = Sample(kReload);
    reload.hand = 0;
    reload.both_hands = true;
    Check(left.Next(reload) == LeftOnly(core::kMagazineOut), "the gun hand takes the magazine and the other is left alone");
    reload.state = kReady;
    Check(left.Next(reload) == LeftOnly(core::kMagazineIn), "and puts it in");
}

void TestAcceptedDryPull() {
    core::DryPull pull;
    constexpr core::FireInput neutral{true, false, false}, press{true, true, false}, sent{true, true, true};
    const auto check = [&](auto input, std::uint64_t at, std::optional<std::uint16_t> rounds = kEmpty) {
        return pull.Next(at, input, rounds);
    };
    Check(!check(press, 1) && !check(sent, 2), "a trigger already held at handoff is not a new press");
    Check(!check(neutral, 3) && pull.NeedsRounds(press), "sample the weapon just before the pull");
    Check(!check(press, 4) && !pull.NeedsRounds(press), "no click before the pad accepts the request");
    Check(!check(press, 15) && check(sent, 27), "a duplicate frame can delay the accepted empty pull");
    Check(!check(sent, 38) && !check(press, 49) && !check(sent, 60), "one click only even across a dropped request");
    for (const auto count : {std::optional<std::uint16_t>{kOneRound}, std::optional<std::uint16_t>{}}) {
        Check(!check(neutral, 70) && !check(press, 81, count) && !check(sent, 92),
              "a last round or an unknown count is not an empty pull");
    }
    Check(!check(neutral, 100) && !check(press, 110) && !check(sent, 300), "expire the pending press");
    Check(!check(neutral, 310) && !check(press, 320) && !check(core::FireInput{}, 330) && !check(sent, 340),
          "lost tracking, a shot or a menu cancels a pending empty click");
    Check(!check(neutral, 350) && !check(press, 360) && !check(neutral, 370) && !check(sent, 380),
          "release without an accepted request cannot cross to a later press");
    Check(!check(neutral, 400) && !check(press, 410) && check(core::FireInput{true, false, true}, 420),
          "a short pull can be released as its previous frame reaches the pad");
}

void TestMagazineEnd() {
    // The attack can enter automatic reload immediately after a shot. Queue the cue with that shot.
    GunFeel feel = Seen(0, kAiming);
    auto live = Sample(kAimFiring, 1);
    live.rounds = kOneRound;
    Check(feel.Next(live) == RightOnly(core::kShot), "ordinary recoil while a round remains");
    live.shots = 2;
    live.rounds = kEmpty;
    live.both_hands = true;
    const auto last = feel.Next(live);
    Check(last[0] == core::kShotSupport && last[1].amplitude == core::kShot.amplitude && last[1].ms == core::kShot.ms,
          "keep the recoil and the supporting hand on the last shot");
    core::HandHaptics hand;
    hand.Next(1000, 0, last[1]);
    const auto automatic = feel.Next(Sample(kReload, 2));
    hand.Next(1030, 0, automatic[1]);
    Check(hand.Next(1080, 0) == core::HandHaptics::Step{}, "the last-round tap is separate from the reload");
    const auto end = hand.Next(1100, 0);
    Check(end.amplitude == .52f && end.ms == 22, "one shorter tap after the recoil survives an immediate reload");
    Check(hand.Next(1220, 0) == core::HandHaptics::Step{}, "no repeat during automatic reload");
    Check(feel.Next(Sample(kReload, 2)) == kQuiet, "an unchanged shot count never arms the cue again");
    GunFeel other = Seen(0, kReady);
    live.rounds.reset();
    live.both_hands = false;
    Check(other.Next(live) == RightOnly(core::kShot), "an unverified counter gives no end signal");
}

void TestEmpty() {
    GunSample pull = Sample(kReady);
    pull.fire_pressed = true;
    pull.rounds = kEmpty;
    for (const std::uint8_t state : {kReady, kFiring, kAiming, kAimFiring}) {
        GunFeel feel = Seen(0, state);
        pull.state = state;
        Check(feel.Next(pull) == RightOnly(core::kEmptyClick), "a trigger pulled on an empty gun that can shoot clicks");
    }
    for (const std::uint8_t state : {kNone, kDrawing, kCharging, kGuard, kReload, kPutAway, kHurt}) {
        GunFeel feel = Seen(0, state);
        pull.state = state;
        Check(feel.Next(pull) == kQuiet, "a gun that cannot shoot does not click, empty or not");
    }

    pull.state = kReady;
    GunFeel feel = Seen();
    pull.rounds.reset();
    Check(feel.Next(pull) == kQuiet, "with the rounds unknown there is never a click");
    pull.rounds = kOneRound;
    Check(feel.Next(pull) == kQuiet, "a loaded gun does not click");
    pull.rounds = kEmpty;
    pull.fire_pressed = false;
    Check(feel.Next(pull) == kQuiet, "an empty gun that nobody fires is quiet");
    pull.fire_pressed = true;
    Check(feel.Next(pull) == RightOnly(core::kEmptyClick), "the click comes with the pull");

    GunFeel first;
    Check(first.Next(pull) == RightOnly(core::kEmptyClick), "also in the first sample: a pull is of that frame alone");
    pull.hand = 0;
    Check(feel.Next(pull) == LeftOnly(core::kEmptyClick), "on the hand that holds the gun");
    pull.both_hands = true;
    Check(feel.Next(pull) == LeftOnly(core::kEmptyClick), "and on that hand only, however many hold it");
}

// Two ticks for one hand in one frame: the stronger one is felt, whichever the code reached last.
void TestStronger() {
    GunFeel feel = Seen(4, kFiring);
    GunSample last = Sample(kReload, 5);
    Check(feel.Next(last) == RightOnly(core::kShot), "the last shot and the reload that follows it feel as the shot");

    GunFeel reloaded = Seen(0, kReload);
    Check(reloaded.Next(Sample(kReady, 1)) == RightOnly(core::kShot), "a shot as the reload ends feels as the shot");

    GunFeel empty = Seen(0, kReload);
    GunSample ended = Sample(kReady);
    ended.fire_pressed = true;
    ended.rounds = kEmpty;
    Check(empty.Next(ended) == RightOnly(core::kMagazineIn), "a pull as the reload ends feels as the magazine, not the click");
    Check(core::kMagazineIn.amplitude > core::kEmptyClick.amplitude, "the magazine is the stronger of the two");

    GunFeel fired = Seen(0, kFiring);
    GunSample shot = Sample(kFiring, 1);
    shot.fire_pressed = true;
    shot.rounds = kEmpty;
    Check(fired.Next(shot) == RightOnly(core::kShot), "the last round, fired, is a shot and not a click");
    shot.both_hands = true;
    shot.shots = 2;
    Check(fired.Next(shot) == Ticks{core::kShotSupport, core::kShot}, "and the other hand of a gun held with two feels it");
}

void TestReset() {
    GunFeel feel = Seen(5);
    feel.Reset();
    Check(feel.Next(Sample(kReady, 50)) == kQuiet, "after a reset the count is a baseline again");
    Check(feel.Next(Sample(kReady, 51)) == RightOnly(core::kShot), "and the next shot is felt");

    GunFeel reloading = Seen();
    reloading.Reset();
    Check(reloading.Next(Sample(kReload)) == kQuiet, "after a reset no state is known, so a reload has no begin to tick");
}

// The maser fires as the finger lets go, and only with a full charge. The hand is told when, once.
void TestCharge() {
    for (const int state : {2, 3, 4, 5, 6}) Check(core::GunHeld(static_cast<std::uint8_t>(state)), "a gun that charges stays in the hand");
    for (const int state : {0, 1, 7, 8, 9, 10, 255}) Check(!core::GunHeld(static_cast<std::uint8_t>(state)), "no gun to aim");
    Check(core::GunAimed(kAiming) && core::GunAimed(kCharging) && core::GunAimed(kAimFiring) && !core::GunAimed(kReady) &&
          !core::GunAimed(kGuard), "aimed while it charges too");
    GunFeel feel = Seen(3, kAiming);
    GunSample charging = Sample(kCharging, 3);
    Check(feel.Next(charging) == kQuiet && feel.Next(charging) == kQuiet, "a charge that grows says nothing");
    charging.charged = true;
    Check(feel.Next(charging) == RightOnly(core::kChargeFull), "full is felt");
    Check(feel.Next(charging) == kQuiet, "once");
    Check(feel.Next(Sample(kAimFiring, 4)) == RightOnly(core::kShot), "and then the shot");
    feel.Reset();
    Check(feel.Next(charging) == kQuiet, "a charge that was full before the gun was followed is no news");
}

}  // namespace

int main() {
    TestCharge();
    TestHistory();
    TestShots();
    TestTwoHands();
    TestBaseline();
    TestReload();
    TestAcceptedDryPull();
    TestMagazineEnd();
    TestEmpty();
    TestStronger();
    TestReset();
    return 0;
}
