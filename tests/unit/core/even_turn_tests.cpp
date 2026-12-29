// A stick turn that is shown by the same angle in every refresh, using optional local replay data.
#include "core/even_turn.h"
#include "core/turn_steps.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#ifdef DS2VR_WITH_REPLAYS
#include "recorded_turn.h"
#endif

namespace {

using core::EvenTurn;
constexpr std::int64_t kRefresh = 11'111'111, kStart = 1'000'000'000;

void Check(bool ok, const std::string& why) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", why.c_str());
    if (!ok) std::exit(1);
}

std::int64_t At(int refresh) { return kStart + refresh * kRefresh; }

struct Steps {
    double worst = 0, off = 0;  // of the even step: the farthest, and the mean square
    int stood = 0, count = 0;
};

// Between the refreshes `from` and `to`, against the stick's own even step.
Steps Judge(const std::vector<float>& shown, int from, int to, float even) {
    Steps out;
    for (int i = from; i < to; ++i) {
        const double step = std::remainder(shown[i] - shown[i - 1], 360.f) / even;
        out.worst = std::max(out.worst, std::abs(step - 1));
        out.off += (step - 1) * (step - 1);
        out.stood += step < .1;
        ++out.count;
    }
    out.off = std::sqrt(out.off / out.count);
    return out;
}

#ifdef DS2VR_WITH_REPLAYS
void HisTurn() {
    EvenTurn even;
    core::TurnSteps steps;
    std::vector<float> drawn, shown, stick;
    std::string line;
    float most = 0;
    for (const auto& r : recorded::kTurn) {
        even.Turned(At(r.number), r.stick * .001f);
        const auto look = even.At(At(r.number), {At(r.number) - r.age * 10'000ll, r.picture * .001f});
        // A picture is some seven refreshes old: before that nobody knows where the stick stood then.
        Check(look.has_value() == (r.number > 8), "every refresh has its heading, " + std::to_string(r.number));
        if (!look) continue;
        stick.push_back(r.stick * .001f), drawn.push_back(look->drawn), shown.push_back(look->shown());
        most = std::max(most, std::abs(look->turn));
        if (auto said = steps.Shown(At(r.number), kRefresh, *look); !said.empty()) line = said;
    }
    Check(line.empty(), "nothing is said while the turn may go on");
    const auto& last = recorded::kTurn.back();
    for (int i = last.number + 1; i < last.number + 20; ++i) {
        even.Turned(At(i), last.stick * .001f);
        if (auto said = steps.Shown(At(i), kRefresh, *even.At(At(i), {At(i) - 90'000'000, last.stick * .001f})); !said.empty()) {
            Check(line.empty(), "the log gets the turn once");
            line = said;
        }
    }
    // From a tenth of a second after the first picture that turns to the last one before the stick is let go.
    constexpr int kFrom = 60, kTo = 260;
    const float step = std::remainder(stick[kTo] - stick[kFrom], 360.f) / (kTo - kFrom);
    const auto before = Judge(drawn, kFrom, kTo, step), after = Judge(shown, kFrom, kTo, step);
    std::printf("a refresh turns %.3f degrees; as drawn %.2f off, at worst %.2f; as shown %.2f, %.2f; turned by %.2f at most\n", step,
                before.off, before.worst, after.off, after.worst, most);
    Check(before.off > .15 && before.worst > .3, "as they were drawn, the pictures of his turn went by uneven steps");
    Check(after.off < .06 && after.worst < .25 && !after.stood, "now each refresh turns the world by the same angle");
    Check(most < 1, "and what goes with it by less than a degree");
    Check(std::abs(shown.back() - stick.back()) < .001f, "the turn ends where the stick ended it");
    Check(line.starts_with("stick turn: ") && line.find(" stood, ") != std::string::npos && line.find("/") != std::string::npos && line.size() < 3000,
          "and step by step: " + line);
    Check(steps.sums().pictures > 200 && steps.sums().drawn_uneven > 20 && steps.sums().uneven * 5 < steps.sums().drawn_uneven,
          "and the status the sums: " + std::to_string(steps.sums().drawn_uneven) + " uneven as drawn, " + std::to_string(steps.sums().uneven) + " as shown");
}
#endif

// Three pictures for a pair that takes four refreshes, as Hybrid 3x has it: one of them stands for a refresh.
void OnePictureStands() {
    EvenTurn even;
    std::vector<float> shown;
    constexpr float kStep = 57.f / 90;
    const auto heading = [](double refresh) { return static_cast<float>(refresh) * kStep; };
    const int cycles[]{3, 4, 3, 3, 4, 3, 4};
    double from = -9;  // the refresh whose heading the last real picture had
    int now = 0;
    for (int i = -40; i < 0; ++i) even.Turned(At(i), heading(i));
    for (int turn = 0; turn < 30; ++turn) {
        const int cycle = cycles[turn % 7];
        for (int i = 0; i < cycle; ++i, ++now) {
            const double content = i < cycle - 3 ? from : from + cycle * (i - (cycle - 3) + 1) / 3.;
            even.Turned(At(now), heading(now));
            const auto look = even.At(At(now), {kStart + static_cast<std::int64_t>(content * kRefresh), heading(content)});
            shown.push_back(look->shown());
        }
        from += cycle;
    }
    const auto after = Judge(shown, 40, now, kStep);
    std::printf("a picture that stands: %.2f off, at worst %.2f\n", after.off, after.worst);
    Check(!after.stood && after.worst < .1, "the picture that stands goes on turning");
}

// With OFXR the mod sees one picture of each pair. A pair after four refreshes in place of three left one of them standing.
void LogOfPairs() {
    core::TurnSteps steps;
    int now = 0;
    std::string line;
    for (int pair = 0; pair < 60 && line.empty(); ++pair) {
        now += pair % 5 == 4 ? 4 : 3;
        const float even = std::min(now, 150) * .63f;
        line = steps.Shown(At(now), kRefresh, {even - 1, even, 1});
    }
    Check(line.find("refreshes for each: 3x:") != std::string::npos && line.find(" 4x:") != std::string::npos &&
              line.find(" 4x252") != std::string::npos && line.find(" 3x189") != std::string::npos, "the log tells the long pairs: " + line);
    Check(steps.sums().cycles[3] > 5 && steps.sums().cycles[2] > 3 * steps.sums().cycles[3] && !steps.sums().uneven, "and so do the sums");
}

void Still() {
    EvenTurn even;
    core::TurnSteps steps;
    for (int i = 0; i < 200; ++i) {
        even.Turned(At(i), 33);
        const auto look = even.At(At(i), {At(i - 5 - i % 4), 33});
        Check(!look || look->turn == 0, "with the stick at rest every picture stays as it was drawn");
        if (look) Check(steps.Shown(At(i), kRefresh, *look).empty(), "and nothing is said of it");
    }
    Check(!steps.sums().pictures, "nor counted");
    even.Turned(At(200), 78);
    Check(!even.At(At(200), {At(195), 33}), "a snap of 45 degrees is not smoothed");
    for (int i = 201; i < 220; ++i) even.Turned(At(i), 78);
    const auto look = even.At(At(219), {At(212), 78});
    Check(look && look->turn == 0, "and after it all goes on");
    Check(!even.At(At(220), {At(200), 78}) && !even.At(At(220), {0, 78}) && !even.At(At(220), {At(221), 78}),
          "a picture from long ago, from no known time or from later says nothing");
}

void LongStop() {
    // The game stops for twelve refreshes in a turn. The world goes on turning for a moment, then it stands, and never leaps back.
    EvenTurn even;
    float last = 0, most = 0;
    for (int i = 0; i < 120; ++i) {
        const float step = 57.f / 90;
        even.Turned(At(i), i * step);
        const int content = i < 60 ? i - 7 : i < 72 ? 53 : i - 7;
        const auto look = even.At(At(i), {At(content), content * step});
        if (!look) continue;
        if (i > 20) Check(look->shown() - last > -.001f, "it never goes back, at " + std::to_string(i));
        most = std::max(most, std::abs(look->turn));
        last = look->shown();
    }
    Check(most <= EvenTurn::kMost && std::abs(last - (119 - 7) * 57.f / 90) < .5f, "the picture is never turned past its margin");
}

}  // namespace

int main() {
#ifdef DS2VR_WITH_REPLAYS
    HisTurn();
#endif
    OnePictureStands();
    LogOfPairs();
    Still();
    LongStop();
}
