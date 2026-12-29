#include "core/rumble.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {

using core::Felt;
using Step = core::VibrationKeeper::Step;

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "%s\n", what);
    std::exit(1);
}

void TestFelt() {
    const float step = Felt(0.001f), menu = Felt(0.1f), crash = Felt(0.25f);
    Check(step > 0.05f && step < 0.1f, "a step is faint, and can be felt");
    Check(menu > 2 * step && crash > menu && Felt(1) == 1, "what is stronger for the game is stronger for the hand");
    Check(Felt(0) == 0 && Felt(1 / 65535.0f) == 0, "nothing, or too little to feel, is still");
    Check(Felt(4) == 1 && Felt(-1) == 0 && Felt(std::numeric_limits<float>::quiet_NaN()) == 0,
          "what a motor cannot do never reaches a controller");
    Check(core::Stronger({0.1f, 0.9f}, {0.5f, 0.2f}) == core::Motors{0.5f, 0.9f}, "each side keeps its own strongest");
}

void TestKeeper() {
    core::VibrationKeeper keeper;
    Check(keeper.Next(1000, 0) == Step::None, "a hand that was still stays still");
    Check(keeper.Next(1010, 0.5f) == Step::Pulse && keeper.Next(1020, 0.5f) == Step::None, "one pulse is enough for a while");
    Check(core::VibrationKeeper::kRenewMs < core::VibrationKeeper::kPulseMs, "a pulse is renewed before it ends");
    Check(keeper.Next(1010 + core::VibrationKeeper::kRenewMs, 0.5f) == Step::Pulse, "and goes on for as long as it is asked");
    Check(keeper.Next(1065, 0.52f) == Step::None && keeper.Next(1066, 0.7f) == Step::Pulse, "another strength is felt at once");
    Check(keeper.Next(1070, 0) == Step::Stop && keeper.Next(1080, 0) == Step::None, "and it stops once, when nobody asks any more");
    Check(keeper.Next(1081, 0.01f) == Step::Pulse, "the next one begins at once, faint or not");
}

void TestHandHaptics() {
    using Kind = core::HandHaptics::Step::Kind;
    using Felt = core::HandHaptics::Step;
    core::HandHaptics hand;
    Check(hand.Next(1000, 0) == Felt{}, "a still hand stays still");
    Check(hand.Next(1000, 0, {0.3f, 25}) == Felt{Kind::Pulse, 0.3f, 25}, "a tick on a still hand is felt as it is");
    Check(hand.Next(1010, 0) == Felt{} && hand.Next(1030, 0) == Felt{}, "and ends by itself, with nothing to stop");

    Check(hand.Next(2000, 0.5f) == Felt{Kind::Pulse, 0.5f, 100}, "the game asks");
    Check(hand.Next(2010, 0.5f, {0.3f, 25}) == Felt{Kind::Pulse, 0.5f, 25}, "a tick never makes the game's vibration weaker");
    Check(hand.Next(2020, 0.5f) == Felt{} && hand.Next(2030, 0.9f) == Felt{}, "the game's pulses do not cut a tick short");
    Check(hand.Next(2035, 0.5f) == Felt{Kind::Pulse, 0.5f, 100}, "and come back the moment it is over");
    Check(hand.Next(2040, 0.2f, {0.35f, 15}) == Felt{Kind::Pulse, 0.35f, 15}, "a tick stronger than the game is felt over it");
    Check(hand.Next(2060, 0) == Felt{}, "the game that lets go meanwhile needs no stop: the tick had taken its place");
    Check(!hand.Next(2061, 0, {0, 25}).ms && !hand.Next(2062, 0, {0.3f, 0}).ms, "an empty tick is nothing");

    Check(hand.Next(3000, 0.5f).kind == Kind::Pulse && hand.Silence(3010) && !hand.Silence(3010),
          "the end of a session stops a hand that vibrates, once");
    hand.Next(4000, 0, {0.3f, 25});
    Check(hand.Silence(4010) && !hand.Silence(4011), "and one that ticks");
    hand.Next(5000, 0, {0.3f, 25});
    Check(!hand.Silence(5100), "but not one whose tick is over");
}

void TestDoubleTick() {
    using Kind = core::HandHaptics::Step::Kind;
    using Felt = core::HandHaptics::Step;
    const core::Tick twice{0.45f, 25, 90};
    core::HandHaptics hand;
    Check(hand.Next(1000, 0, twice) == Felt{Kind::Pulse, 0.45f, 25}, "the first of two");
    Check(hand.Next(1030, 0) == Felt{} && hand.Next(1080, 0) == Felt{}, "then a pause");
    Check(hand.Next(1090, 0) == Felt{Kind::Pulse, 0.45f, 25}, "and the second, as strong and as long");
    Check(hand.Next(1200, 0) == Felt{} && hand.Next(1300, 0) == Felt{}, "and no third");

    Check(hand.Next(2000, 0.5f).kind == Kind::Pulse, "the game asks");
    Check(hand.Next(2010, 0.5f, twice) == Felt{Kind::Pulse, 0.5f, 25}, "a double tick over the game is never weaker than it");
    Check(hand.Next(2040, 0.5f) == Felt{Kind::Pulse, 0.5f, 100}, "the game fills the pause");
    Check(hand.Next(2100, 0.5f) == Felt{Kind::Pulse, 0.5f, 25}, "and gives way to the second");
    Check(hand.Next(2130, 0.5f) == Felt{Kind::Pulse, 0.5f, 100}, "then comes back");

    hand.Next(3000, 0, twice);
    Check(hand.Silence(3010) && hand.Next(3100, 0) == Felt{}, "the end of a session drops a second tick that was due");
    Check(core::StrongerTick({0.3f, 25}, twice) == twice && core::StrongerTick({0.3f, 25}, {}) == core::Tick{0.3f, 25},
          "of two ticks at once the stronger is felt");
}

void TestCargoTicks() {
    Check(!core::kStowBlocked.again_ms && core::kStowBlocked.ms > 2 * core::kStowed.ms &&
              core::kStowBlocked.ms <= 100 && core::kStowBlocked.amplitude < core::kTaken.amplitude,
          "a rejected shoulder return has a distinct longer single tick");
    Check(core::kTaken.amplitude > core::kPutDown.amplitude && core::kStowed.again_ms > core::kStowed.ms &&
              !core::kTaken.again_ms && !core::kPutDown.again_ms && core::kStowed.ms <= 30 && core::kTaken.ms <= 30,
          "short ticks: firm when taken, softer when put down, twice when stowed");
}

constexpr core::Tick kNews{0.35f, 40, 0, 0, 0, core::TickRank::Message};
constexpr core::Tick kAhead{1.0f, 90, 170, 0, 0, core::TickRank::Danger, 3};
constexpr core::Tick kHand{0.3f, 25};
constexpr core::Tick kBlow{0.7f, 45, 0, 0, 0, core::TickRank::Blow}, kStopped{0.7f, 45, 90, 0, 0, core::TickRank::Blow};

void TestOrder() {
    Check(core::StrongerTick(kAhead, kHand) == kHand && core::StrongerTick(kHand, kAhead) == kHand,
          "what the hand is doing goes before a danger, however strong the danger is");
    Check(core::StrongerTick(kHand, kBlow) == kBlow && core::StrongerTick(kBlow, kHand) == kBlow, "a blow goes before both");
    Check(core::StrongerTick(kNews, kAhead) == kAhead && core::StrongerTick(kAhead, kNews) == kAhead, "and a message goes last");
    Check(core::StrongerTick(kNews, {}) == kNews && core::StrongerTick({}, kNews) == kNews &&
              core::StrongerTick(kNews, {0.9f, 0, 0, 0, 0, core::TickRank::Blow}) == kNews,
          "an empty tick takes no turn");
}

void TestWaiting() {
    using Kind = core::HandHaptics::Step::Kind;
    using Felt = core::HandHaptics::Step;
    const Felt news{Kind::Pulse, 0.35f, 40}, hit{Kind::Pulse, 0.7f, 45};
    core::HandHaptics hand;
    Check(hand.Next(1000, 0, kStopped) == hit && hand.Next(1010, 0, kNews) == Felt{}, "a message waits while a blow is felt");
    Check(hand.Next(1060, 0) == Felt{} && hand.Next(1090, 0) == hit, "it does not come between the two taps of the blow");
    Check(hand.Next(1140, 0) == Felt{} && hand.Next(1195, 0) == news && hand.Next(1300, 0) == Felt{}, "and is felt once, after a pause");

    Check(hand.Next(2000, 0, kNews) == news && hand.Next(2010, 0, kBlow) == hit, "a blow cuts a message short");
    Check(hand.Next(3000, 0, kStopped) == hit && hand.Next(3010, 0, kNews) == Felt{} && hand.Next(3020, 0, kAhead) == Felt{} &&
              hand.Next(3030, 0, kNews) == Felt{} && hand.Next(3090, 0) == hit && hand.Next(3200, 0) == Felt{Kind::Pulse, 1, 90},
          "of two that wait the more pressing is kept");
    Check(hand.Silence(3210) && hand.Next(3400, 0) == Felt{}, "and the end of a session ends its taps");

    hand.Next(4000, 0, kStopped);
    hand.Next(4010, 0, kNews);
    Check(hand.Next(4090, 0) == hit && hand.Next(4090 + core::HandHaptics::kWaitsMs, 0) == Felt{}, "one that waited too long is dropped");
    hand.Next(5000, 0, kStopped);
    hand.Next(5010, 0, kNews);
    Check(hand.Silence(5020) && hand.Next(5030, 0) == Felt{}, "nothing waits past the end of a session");
}

void TestManyTaps() {
    using Kind = core::HandHaptics::Step::Kind;
    using Felt = core::HandHaptics::Step;
    const Felt tap{Kind::Pulse, 1, 90};
    core::HandHaptics hand;
    Check(hand.Next(1000, 0, kAhead) == tap && hand.Next(1100, 0) == Felt{} && hand.Next(1170, 0) == tap &&
              hand.Next(1300, 0) == Felt{} && hand.Next(1340, 0) == tap && hand.Next(1510, 0) == Felt{} && hand.Next(1700, 0) == Felt{},
          "three taps, evenly apart, and no fourth");
    Check(hand.Next(2000, 0, kAhead) == tap && hand.Next(2050, 0, kHand) == Felt{Kind::Pulse, 0.3f, 25} && hand.Next(2170, 0) == Felt{},
          "what the hand does ends the taps of a danger, or they would read as its own");
    Check(hand.Next(3000, 0, core::kStowed).kind == Kind::Pulse && hand.Next(3020, 0, kBlow).kind == Kind::Pulse &&
              hand.Next(3090, 0) == Felt{},
          "a blow that was only softened never ends in a second tap");
}

void TestGamepadHold() {
    using Hold = core::GamepadHold::Step;
    core::GamepadHold hold;
    Check(!hold.Next(false, 0), "without VR the player chooses");
    Check(hold.Next(true, 0) == Hold{0, true} && !hold.Next(true, 0), "with VR the player is locked to the gamepad once");
    Check(hold.Next(false, 0) == Hold{0, false} && !hold.Next(false, 0), "and let go once, when VR ends");
    Check(hold.Next(true, 0) == Hold{0, true}, "locked again when VR is back");
    Check(hold.Next(true, 1) == Hold{0, false} && hold.Next(true, 1) == Hold{1, true},
          "another player of the game's lets the first one go before it is locked itself");
    Check(hold.Forget() == 1 && !hold.Forget() && !hold.Next(false, 1), "a lock let go without the game is not let go twice");
}

}  // namespace

int main() {
    TestFelt();
    TestKeeper();
    TestHandHaptics();
    TestDoubleTick();
    TestCargoTicks();
    TestOrder();
    TestWaiting();
    TestManyTaps();
    TestGamepadHold();
    return 0;
}
