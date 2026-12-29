#include "core/cargo_strike.h"
#ifdef DS2VR_WITH_REPLAYS
#include "recorded_crates.h"
#include "recorded_throws.h"
#endif

#include <algorithm>
#include <cstdio>
#include <optional>

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

// A held crate in the right hand, swung out from in front of the chest.
struct Swing {
    core::CargoStrike strike;
    core::Pose head{};
    core::GripSample hands{0};
    std::uint64_t tick = 100;
    int presses = 0;
    std::optional<bool> enemy = true;  // in reach of the game's blow, or nothing known
    static constexpr core::CargoHold kPiece{1, 77};

    Swing() {
        hands.curls[1] = {0.5f, 1.0f, 0.5f};
        hands.grips[0] = core::Pose{{}, {-0.21f, -0.40f, -0.20f}};
    }
    bool At(float out, float grip = 1.0f) {
        tick += 20;
        hands.curls[1].grip = grip;
        hands.grips[1] = core::Pose{{}, {0.21f, -0.27f, -0.17f - out}};
        const bool pressed = strike.Press(tick, head, hands, kPiece, enemy);
        presses += pressed;
        return pressed;
    }
    void Rest(int ticks) { for (int i = 0; i < ticks; ++i) At(0); }
};

void Moving() {
    Swing swing;
    swing.Rest(8);
    for (int i = 1; i <= 8; ++i) swing.At(i * 0.06f);  // still going at the end of the sampling: no stop at all
    for (int i = 0; i < 6; ++i) swing.At(0.48f + i * 0.06f);
    Check(swing.presses >= 1, "a moving swing with the grip closed requests one strike");
    Check(swing.presses <= 5, "and only one short press");
}

void Stopped() {
    for (const auto enemy : {std::optional(true), std::optional<bool>()}) {
        Swing swing;
        swing.enemy = enemy;
        swing.Rest(8);
        for (int i = 1; i <= 6; ++i) swing.At(i * 0.07f);
        for (int i = 0; i < 6; ++i) swing.At(0.42f);
        Check((swing.presses >= 1) == enemy.has_value(), "a swing that stops still strikes an enemy, and only one who is known");
    }
}

// A long throw is a closed hand that goes out for more than 120 ms. Only an enemy in reach makes a blow of it on the way.
void LongThrow() {
    for (const float step : {0.04f, 0.05f, 0.06f, 0.08f, 0.10f}) {
        Swing swing;
        swing.enemy.reset();
        swing.Rest(8);
        const int steps = static_cast<int>(1.1f / step);
        for (int i = 1; i <= steps; ++i) swing.At(i * step);
        swing.At((steps + 1) * step, 0.2f);
        for (int i = 0; i < 6; ++i) swing.At(steps * step, 0.0f);
        Check(swing.presses == 0, "with nothing known about enemies, a hand that still goes out keeps its throw");
    }
}

void Nobody() {
    for (const bool stops : {false, true}) {
        Swing swing;
        swing.enemy = false;
        swing.Rest(8);
        for (int i = 1; i <= 14; ++i) swing.At((stops ? std::min(i, 6) : i) * 0.07f);
        Check(swing.presses == 0, "with nobody in reach a swing is only a moving hand");
    }
    Swing arrives;
    arrives.enemy = false;
    arrives.Rest(8);
    for (int i = 1; i <= 6; ++i) arrives.At(i * 0.07f);
    arrives.enemy = true;
    for (int i = 0; i < 6; ++i) arrives.At(0.42f);
    Check(arrives.presses >= 1, "an enemy who comes into reach during the swing is struck");
}

#ifdef DS2VR_WITH_REPLAYS
// He swings a crate through and keeps it before he throws it. The game's blow would fling it away, so until an enemy is known to be
// in reach it stays in his hand.
void HisPractice() {
    const auto& rows = recorded::kPractice;
    for (const double hz : {72., 90., 120., 140.}) for (int phase = 0; phase < 8; ++phase) for (const auto enemy : {std::optional<bool>(), std::optional(false), std::optional(true)}) {
        core::CargoStrike strike;
        core::GripSample hands{0};
        hands.curls[1] = {0.0f, 1.0f, 0.5f};
        int presses = 0;
        for (double t = rows.front().ms + phase * 125 / hz; t < rows.back().ms; t += 1000 / hz) {
            std::size_t i = 0;
            while (rows[i + 1].ms <= t) ++i;
            const auto part = static_cast<float>((t - rows[i].ms) / (rows[i + 1].ms - rows[i].ms));
            hands.grips[0] = core::Pose{{}, rows[i].other + (rows[i + 1].other - rows[i].other) * part};
            hands.grips[1] = core::Pose{{}, rows[i].crate + (rows[i + 1].crate - rows[i].crate) * part};
            presses += strike.Press(static_cast<std::uint64_t>(5000 + t), {}, hands, Swing::kPiece, enemy);
        }
        if (enemy == true) Check(presses > 0, "his swing is a blow for an enemy in reach");
        else Check(presses == 0, "his swing before a throw keeps the crate while no enemy is known to be in reach");
    }
}

// His fight with a crate, as his hands went: from beside the head, across the body and back, over the shoulder, held by the grip or
// by the trigger alone. Six of the eight end with the hand closed and two are thrown. None was a blow.
struct Played {
    int presses = 0;
    std::optional<double> first;  // the row's milliseconds at the first press
};

Played Play(const std::vector<recorded::Carried>& rows, double hz, int phase, std::optional<bool> enemy) {
    Played played;
    core::CargoStrike strike;
    core::GripSample hands{0};
    for (double t = phase * 125 / hz; t < rows.back().ms; t += 1000 / hz) {
        std::size_t i = 0;
        while (rows[i + 1].ms <= t) ++i;
        const auto &a = rows[i], &b = rows[i + 1];
        const auto part = static_cast<float>((t - a.ms) / (b.ms - a.ms));
        const auto at = [&](const int (&from)[3], const int (&to)[3]) {
            const auto one = [&](int k) { return .001f * (static_cast<float>(from[k]) + part * static_cast<float>(to[k] - from[k])); };
            return core::Pose{{}, {one(0), one(1), one(2)}};
        };
        hands.grips = {at(a.other, b.other), at(a.crate, b.crate)};
        hands.curls[1] = {.01f * static_cast<float>(a.trigger), .01f * static_cast<float>(a.grip), .5f};
        if (!strike.Press(static_cast<std::uint64_t>(5000 + t), {}, hands, Swing::kPiece, enemy)) continue;
        ++played.presses;
        if (!played.first) played.first = t;
    }
    return played;
}

void HisFight() {
    int blows = 0, all = 0;
    for (const auto& rows : recorded::kCrateBlows) for (const double hz : {60., 72., 90., 120., 140.}) for (int phase = 0; phase < 8; ++phase) {
        const auto played = Play(rows, hz, phase, true);
        ++all;
        blows += played.presses > 0;
        Check(played.presses * 1000 / hz < 110, "one press for one swing");
        for (const auto& row : rows) if (row.grip < 40 && row.trigger < 40 && played.first)
            Check(*played.first < row.ms, "and before the hand opens: the game's blow throws the crate itself");
        for (const auto nobody : {std::optional(false), std::optional<bool>()})
            Check(!Play(rows, hz, phase, nobody).presses, "a swing at nobody keeps the crate");
    }
    if (blows != all) std::printf("FAIL: %d of his %d swings with a crate are blows\n", blows, all), ++failures;
    for (const auto& rows : recorded::kCrateCarried) for (const double hz : {60., 72., 90., 120., 140.}) for (int phase = 0; phase < 8; ++phase)
        Check(!Play(rows, hz, phase, true).presses, "a crate that is lifted, lowered or lost for a moment strikes nobody, with an enemy in reach");
}
#endif

void Thrown() {
    Swing swing;
    swing.Rest(8);
    for (int i = 1; i <= 7; ++i) swing.At(i * 0.07f);
    swing.At(0.60f, 0.2f);  // the hand opens at full speed
    for (int i = 0; i < 6; ++i) swing.At(0.60f + i * 0.07f, 0.0f);
    Check(swing.presses == 0, "a throw that opens at the top of its speed never asks for a strike");
}

void Others() {
    Swing both;
    both.Rest(8);
    both.hands.curls[0] = {0.8f, 0.9f, 0.5f};  // the other hand is closed too
    for (int i = 1; i <= 8; ++i) both.At(i * 0.06f);
    for (int i = 0; i < 6; ++i) both.At(0.48f);
    Check(both.presses >= 1, "a closed other hand does not stop the strike");
    Swing free_hand;
    free_hand.Rest(8);
    for (int i = 1; i <= 8; ++i) {
        free_hand.hands.grips[0] = core::Pose{{}, {-0.21f, -0.40f, -0.20f - i * 0.06f}};
        free_hand.At(0);
    }
    Check(free_hand.presses == 0, "the empty hand punching never swings the crate");
    Swing open;
    open.Rest(8);
    for (int i = 1; i <= 8; ++i) open.At(i * 0.06f, 0.3f);
    Check(open.presses == 0, "an open hand holds nothing to swing");
}

}  // namespace

int main() {
    Moving();
    Stopped();
    LongThrow();
    Nobody();
#ifdef DS2VR_WITH_REPLAYS
    HisPractice();
    HisFight();
#endif
    Thrown();
    Others();
    return failures ? 1 : 0;
}
