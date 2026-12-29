// The revolver has no magazine that a hand could carry. The left hand brings a closed fist from the hip, shows nothing in it, and
// the game's own reload opens the gun, throws the cases out and loads the whole set.
#include <cmath>

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_hands.h"
#endif
#include "reload_attempt.h"

namespace {

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_revolver.inl"
#endif

constexpr core::Vec3 kEyes{0, 1.7f, 0};
constexpr int kRounds = 5;

// The gun of the game: B from the aim starts its reload, unless the drum is full, and nothing else loads it.
struct Revolver : Attempt {
    int rounds, interval, loads = 0, pressed = 0, taken = 0;
    std::uint64_t busy_until = 0;
    bool empty_fist = true;  // no frame has shown a magazine or closed the fingers around one

    explicit Revolver(int loaded, int step = 14, bool manual = true) : rounds(loaded), interval(step) {
        rifle = pistol = as_arms = native_aim = true;
        sight = false;
        raise_ms = 250;
        extra = R"(, "drum": true)";
        controls.input.left.trigger = 0;
        feed.SetManualReload(manual);
    }
    void Settle() {
        for (; pressed < presses; ++pressed) if (taken < native_reloads && ++taken && rounds < kRounds) busy_until = now + 1500, ++loads;
        if (reloading && now >= busy_until) rounds = kRounds;
        reloading = now < busy_until;
        const auto& drawn = feed.drawn_magazines();
        empty_fist = empty_fist && !drawn.fresh && !drawn.empty && !carries;
    }
#ifdef DS2VR_WITH_REPLAYS
    // Returns when the reload began, in the time of the recording, or nothing.
    std::optional<int> Replay(std::span<const RecordedHands> rows, int until) {
        std::optional<int> began;
        for (int t = 0; t < until; t += interval) {
            const auto hands = At(rows, t);
            Play(hands, kEyes, controls);
            const int before = loads;
            Send(hands.left_grip, interval);
            Settle();
            if (loads > before) began = t;
        }
        return began;
    }
#endif
    void Shoot() {
        controls.input.right.trigger = 1;  // from the hip: the shot leaves after a short steady aim
        for (int ms = 0; ms < 550; ms += interval) Send(controls.input.left.squeeze, interval), Settle();
        controls.input.right.trigger = 0;
        for (int i = 0; i < 4; ++i) Send(controls.input.left.squeeze, interval), Settle();
    }
};

#ifdef DS2VR_WITH_REPLAYS
void EveryLiftOfHisLoadsIt() {
    int failures = 0;
    for (const auto& lift : kLifts) for (const int interval : {8, 11, 14, 20, 33}) for (const bool manual : {true, false}) {
        Revolver a(0, interval, manual);
        const auto began = a.Replay(lift.rows, 4000);
        if (a.loads != 1 || a.rounds != kRounds || !began || *began >= lift.opens || !a.empty_fist) {
            std::fprintf(stderr, "lift of %s, %d ms frames, by hand %d: %d loads, began %d, %s, %s\n", lift.when, interval, manual, a.loads,
                         began.value_or(-1), a.empty_fist ? "nothing shown" : "a magazine shown", a.feed.reload_refusal());
            ++failures;
        }
        a.Shoot();
        if (!a.shots) ++failures;
    }
    Check(!failures, "the closed fist that arrives at the gun starts the game's reload, with nothing in the hand");
}

// At 39:27 he pressed B with all five rounds in the drum, and could not shoot for 14 seconds.
void BNeverTakesTheRoundsAway() {
    for (const int rounds : {5, 3, 0}) {
        Revolver a(rounds);
        a.Replay(kFourth, 160);
        for (int i = 0; i < 3; ++i) {
            a.controls.input.right.secondary = true;
            for (int k = 0; k < 6; ++k) a.Send(0, 14), a.Settle();
            a.controls.input.right.secondary = false;
            for (int k = 0; k < 6; ++k) a.Send(0, 14), a.Settle();
        }
        Check(a.presses >= 1, "B is the game's own reload on this gun");
        for (int k = 0; k < 120; ++k) a.Send(0, 14), a.Settle();
        const int before = a.shots;
        a.Shoot();
        Check(a.shots > before, "the very next pull of the trigger fires");
        Check(a.empty_fist && a.wishes.empty(), "nothing falls and nothing is asked of a magazine that does not exist");
    }
}

void TheHandOnItsWayBlocksNothing() {
    Revolver a(3);
    a.Replay(kFourth, 600);  // closed at the hip and on its way
    a.Shoot();
    Check(a.shots > 0 && !a.loads, "a shot on the way is a shot, and the reload waits for another lift");
}
#endif

void OtherMovesLoadNothing() {
    Revolver swing(3);  // the fist closes at the hip and swings beside the body, as he runs
    for (int t = 0; t < 4000; t += 14) {
        const float part = .5f - .5f * std::cos(float(t) / 1000 * 9);
        swing.controls.pose.left.grip = {true, true, {{}, kEyes + core::Vec3{-.30f, -.62f + .25f * part, -.05f - .30f * part}}};
        swing.controls.pose.right.grip = {true, true, {{.6f, 0, 0, .8f}, kEyes + core::Vec3{.24f, -.33f, -.12f}}};
        swing.controls.input.left.squeeze = 1;
        swing.controls.input.left.trigger = 0;
        swing.controls.input.right.squeeze = swing.controls.input.right.trigger = 0;
        swing.Send(t < 200 ? 0.f : 1.f, 14);
        swing.Settle();
    }
    Check(!swing.loads && !swing.presses, "an arm that swings away from the gun loads nothing");

#ifdef DS2VR_WITH_REPLAYS
    // Opened on the way, 26 to 35 cm short of the gun, and then moved on to it. From 24 cm an open hand counts as at the gun.
    for (const int opens : {400, 480, 560}) for (const int interval : {8, 14, 33}) {
        Revolver open(3, interval);
        for (int t = 0; t < 4000; t += interval) {
            auto hands = At(kFourth, t);
            if (t >= opens) hands.left_grip = 0;
            Play(hands, kEyes, open.controls);
            open.Send(hands.left_grip, interval);
            open.Settle();
        }
        Check(!open.loads && !open.presses, "a hand that opens on the way brings nothing");
    }

    Revolver held(3);  // it closes around the gun itself
    auto rows = std::vector(std::begin(kFourth), std::end(kFourth));
    for (auto& row : rows) row = {row.ms, kFourth[8].left, row.ms > 519 ? 1.f : 0.f, 0, kFourth[8].right, 0, 0};
    held.Replay(rows, 4000);
    Check(!held.loads, "a second hand that takes the gun does not load it");
#endif
}

#ifdef DS2VR_WITH_REPLAYS
void OneLiftLoadsOnce() {
    Revolver a(0);
    auto rows = std::vector(std::begin(kFourth), std::end(kFourth));
    for (auto& row : rows) if (row.ms > 1000) row.left_grip = 1;  // it never opens
    a.Replay(rows, 4000);
    a.rounds = 2;
    a.Replay(std::span(rows).last(2), 1000);
    Check(a.loads == 1, "a fist that stays at the gun loads it once");
    a.Replay(kSecond, 4000);
    Check(a.loads == 2, "and the next lift loads it again");
}
#endif

}  // namespace

int main() {
#ifdef DS2VR_WITH_REPLAYS
    EveryLiftOfHisLoadsIt();
    BNeverTakesTheRoundsAway();
    TheHandOnItsWayBlocksNothing();
#endif
    OtherMovesLoadNothing();
#ifdef DS2VR_WITH_REPLAYS
    OneLiftLoadsOnce();
#endif
}
