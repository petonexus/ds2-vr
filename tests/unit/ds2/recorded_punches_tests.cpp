// His own strokes, through everything between the tracked hands and the hit. The enemy stands wherever the stroke goes, ahead
// or to the side.
#include "thrown_punch.h"

namespace {

constexpr std::array<float, 7> kTurns{0, 30, -30, 60, -60, 90, -90};

// Turned far enough, some of the strokes would go through his own neck. No hand does that, and one that seems to may count
// or not.
bool ThroughHimself(const RecordedPunch& punch, float turned) {
    const auto from = At(punch, static_cast<float>(punch.start));
    const float turn = turned * std::numbers::pi_v<float> / 180;
    const auto side = from.hands[punch.side] - from.eyes.position;
    const float least = std::min(.15f, std::hypot(side.x, side.z) - .02f);
    for (float ms = 0; ms < 300; ms += 10) {
        const auto d = At(punch, static_cast<float>(punch.start) + ms).hands[punch.side] - from.hands[punch.side];
        if (std::hypot(side.x + d.x * std::cos(turn) - d.z * std::sin(turn), side.z + d.x * std::sin(turn) + d.z * std::cos(turn)) < least) return true;
    }
    return false;
}

struct Count {
    int all = 0, hit = 0;
};
Count Each(const Trial& like, const char* why) {
    Count count;
    for (const auto& punch : kRecordedPunches)
        for (const float turned : kTurns) {
            Trial trial = like;
            trial.turned = turned;
            const auto o = Throw(punch, trial);
            ++count.all;
            count.hit += o.hits == 1;
            Check(o.hits <= 1 && o.punches <= 1, "one stroke never gives two hits");
            if (!why || (!o.punches && ThroughHimself(punch, turned))) continue;
            if (o.hits != 1 || o.punches != 1)
                std::fprintf(stderr, "stroke %td turned %.0f at %d poses and %d updates\n", &punch - kRecordedPunches.data(), turned, trial.rate, trial.updates);
            Check(o.punches == 1 && o.hits == 1 && !o.other_move, why);
            Check(o.touches[punch.side] == 1 && !o.touches[1 - punch.side], "and the hand that struck is the one that feels it");
        }
    return count;
}

// Straight ahead of the eyes, or up to a right angle away from them, to either side.
void EveryWay() {
    const struct {
        int rate, updates, phase;
    } timings[] = {{30, 30, 0}, {30, 90, 11}, {45, 60, 5}, {72, 30, 11}, {72, 90, 0}, {90, 60, 3}, {120, 120, 0}};
    for (const auto& t : timings) {
        Trial trial{.rate = t.rate, .updates = t.updates, .phase = t.phase};
        const auto count = Each(trial, "each of his strokes hits once, whichever way it goes");
        Check(count.all == 105 && count.hit >= 95, "nearly all of the ways are possible");
        trial.beside = true;
        Each(trial, "so does one that only passes the enemy on its way");
    }
}

// A hook from beside the hip, as fast as a blow with the whole arm is, is one too. Turned a right angle inwards it would go
// through his own body.
void Hooks() {
    for (const int rate : {28, 30, 45, 72, 90, 120})
        for (const auto& hook : kRecordedHooks)
            for (const float inwards : {60.f, 30.f, 0.f, -30.f, -60.f, -90.f})
                for (const bool stick : {false, true}) {
                    const auto o = Throw(hook, {.turned = hook.side ? -inwards : inwards, .rate = rate, .stick = stick});
                    if (o.hits != 1) std::fprintf(stderr, "hook of hand %zu turned %.0f inwards at %d poses: %zu punches\n", hook.side, inwards, rate, o.punches);
                    Check(o.punches == 1 && o.hits == 1 && !o.other_move, "each of his two hooks from beside the hip hits once, whichever way it goes");
                }
}

void RunsOn() {
    for (const float runs : {-2.f, 2.f})
        for (const int rate : {30, 72, 120}) {
            Trial trial{.rate = rate, .runs = runs, .beside = true};
            Each(trial, "an enemy who was touched and ran on before the game was ready is hit too");
        }
}

// Four of the seven were lost to another move of the game, which it begins for the same button while the stick is pushed.
void Running() {
    for (const int rate : {30, 72, 120}) Each({.rate = rate, .stick = true}, "a punch from a run is still a punch");
}

// What each part is worth, on the same strokes: were one of them to stop working, these numbers would say it.
void Worth() {
    const auto all = Each({.rate = 30}, nullptr), before = Each({.rate = 30, .gaps = false, .along = false}, nullptr);
    Check(all.hit >= 95 && before.hit + 40 < all.hit, "the distance to the enemy and the way of the fist earn 40 strokes to the side");
    Trial past{.rate = 30, .runs = 2, .beside = true};
    const auto kept = Each(past, nullptr);
    past.known = false;
    const auto stays = Each(past, nullptr);
    past.along = false;
    const auto now_only = Each(past, nullptr);
    Check(kept.hit >= 95 && stays.hit < kept.hit && now_only.hit < stays.hit, "the kept way counts, and so does whom it was at");
}

// The hit pushes the way the fist went, not the way the body looks.
void Pushes() {
    for (const float turned : {-60.f, 0.f, 60.f})
        for (const std::size_t i : {1u, 7u, 10u}) {
            const auto o = Throw(kRecordedPunches[i], {.turned = turned});
            Check(o.hits == 1 && core::Length(o.push) > .01f, "a hit on the way of the fist");
            Check((o.push.x * o.way.x + o.push.y * o.way.y) / core::Length(o.push) > .7f, "goes the way of the fist");
        }
}

// The line for the log says what became of it.
void Told() {
    const auto o = Throw(kRecordedPunches[1], {.turned = 30});
    Check(o.line.find("\"by_fist\": 1") != o.line.npos && o.line.find("\"past_ms\": ") != o.line.npos && o.line.find("\"gap_cm\": ") != o.line.npos,
          "how far the enemy was, and how long ago the fist was at him");
}

}  // namespace

int main() {
    EveryWay();
    Hooks();
    RunsOn();
    Running();
    Worth();
    Pushes();
    Told();
}
