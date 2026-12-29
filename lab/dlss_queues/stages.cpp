#include "stages.h"

#include <algorithm>
#include <format>

namespace queues {
namespace {

constexpr UINT kSettle = 6;  // frames at the start of a run that are not counted

// The middle time of the frames that count.
Time Middle(const Ran& ran) {
    std::vector<double> whole, drawing, dlss;
    for (std::size_t i = ran.times.size() > 2 * kSettle ? kSettle : 0; i < ran.times.size(); ++i) {
        whole.push_back(ran.times[i].whole);
        drawing.push_back(ran.times[i].drawing);
        dlss.push_back(ran.times[i].dlss);
    }
    return {Median(whole), Median(drawing), Median(dlss)};
}

Difference CompareAll(const std::vector<Picture>& one, const std::vector<Picture>& other) {
    Difference all;
    for (std::size_t i = 0; i < one.size(); ++i) {
        const Difference eye = Compare(one[i], other[i]);
        all.pixels += eye.pixels;
        all.largest = std::max(all.largest, eye.largest);
    }
    return all;
}

std::string Words(const Saved& saved) {
    return std::format("one after the other {:.3f} ms, at once {:.3f} ms, saved {:.3f} ms ({:.3f} to {:.3f})", saved.a / 1000, saved.b / 1000,
                       saved.middle / 1000, saved.least / 1000, saved.most / 1000);
}

}  // namespace

Answers Ask(Bench& bench, const Wanted& wanted, const std::function<void(const std::string&)>& say) {
    Answers answers;
    // A B B A of two plans, some rounds of it.
    const auto against = [&](Plan a, Plan b, Time* middle_b = nullptr) {
        std::vector<Round> rounds;
        for (UINT i = 0; i < wanted.rounds; ++i) {
            const double a1 = Middle(bench.Run(a)).whole;
            const Time b1 = Middle(bench.Run(b));
            const double b2 = Middle(bench.Run(b)).whole;
            rounds.push_back({a1, b1.whole, b2, Middle(bench.Run(a)).whole});
            if (middle_b) *middle_b = b1;
        }
        return Compare(rounds);
    };
    try {
        // What one eye holds on the card, and whether it comes back.
        Plan plan{Way::After, 1, Drawing::Mixed, 0, 4};
        answers.mb_before = bench.card().MemoryMb();
        bench.Run(plan);
        answers.mb_used = bench.card().MemoryMb();
        bench.Forget();
        answers.mb_released = bench.card().MemoryMb();
        bench.Run(plan);
        answers.mb_again = bench.card().MemoryMb();
        say(std::format("memory: {:.0f} MB before, {:.0f} with one eye, {:.0f} after giving it back, {:.0f} with a new one", answers.mb_before, answers.mb_used,
                        answers.mb_released, answers.mb_again));

        // The same frames on either queue have to make the same picture. The drawing queue against itself says what "the same" is.
        plan = {Way::After, wanted.eyes, Drawing::Mixed, wanted.units.value_or(8), wanted.frames, true};
        const auto first = bench.Run(plan).pictures;
        answers.colours = Colours(first[0]);
        answers.again = CompareAll(first, bench.Run(plan).pictures);
        plan.way = Way::Beside;
        answers.beside = CompareAll(first, bench.Run(plan).pictures);
        plan.units = 0;
        answers.compute = CompareAll(first, bench.Run(plan).pictures);
        const std::size_t all = first.size() * first[0].pixels.size();
        const auto differ = [&](const char* what, const Difference& difference) {
            return std::format("{} {} of {} pixels differ, by {} steps at most", what, difference.pixels, all, difference.largest);
        };
        say(std::format("picture: {} colours; {}; {}; {}: {}", answers.colours, differ("drawing queue again", answers.again),
                        differ("compute queue", answers.compute), differ("compute queue beside drawing", answers.beside),
                        answers.same() ? "the same" : "NOT the same"));

        plan.pictures = false;
        answers.alone_compute = Middle(bench.Run(plan)).dlss;
        plan.way = Way::After;
        answers.alone_direct = Middle(bench.Run(plan)).dlss;
        say(std::format("alone, {} eyes: {:.3f} ms on the drawing queue, {:.3f} ms on the compute queue", wanted.eyes, answers.alone_direct / 1000,
                        answers.alone_compute / 1000));

        if (wanted.beside) {
            Plan two{Way::After, 2, Drawing::Mixed, 0, wanted.frames}, at_once = two;
            at_once.way = Way::Split;
            answers.split = against(two, at_once);
            say("two eyes, one on each queue: " + Words(answers.split));

            for (const Drawing drawing : {Drawing::Mixed, Drawing::Pixels, Drawing::Triangles}) {
                Plan after{Way::After, wanted.eyes, drawing, wanted.units ? *wanted.units : bench.Units(drawing, wanted.drawing_ms * 1000), wanted.frames};
                Plan beside = after;
                beside.way = Way::Beside;
                Time slowed;
                const double alone = Middle(bench.Run(after)).drawing;
                const Saved saved = against(after, beside, &slowed);
                answers.drawings.push_back({drawing, after.units, alone, slowed.drawing, saved});
                say(std::format("{} eyes beside {} ({} units): {}; the drawing {:.3f} ms alone, {:.3f} ms beside", wanted.eyes, Name(drawing), after.units,
                                Words(saved), alone / 1000, slowed.drawing / 1000));
            }
        }
        answers.whole = true;
    } catch (const OutOfTime&) {
        say("the time ran out here; what stands above is good");
    }
    return answers;
}

}  // namespace queues
