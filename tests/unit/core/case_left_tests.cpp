// The left wrist follows the load while the right hand holds the spray, in any direction.
#include "core/case_left.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "case left: %s\n", why);
    std::exit(1);
}

using core::CaseLeft, core::CaseWatch, core::LoadWear, core::SeenCase;

SeenCase Seen(std::uint64_t id, std::uint8_t percent, bool load = false) { return {id, percent, load}; }

// The load says its most worn case, and rises only when a case was mended.
void Load() {
    LoadWear load;
    CaseWatch watch;
    std::uint64_t now = 100000;
    const auto reads = [&](std::initializer_list<LoadWear::Case> cases) {
        load.Read({cases.begin(), cases.size()});
        now += 250;
        return watch.Follow(now, SeenCase{load.id(), load.percent(), true});
    };
    Check(!reads({}), "no load, no number");
    Check(reads({{1, 20}, {2, 70}}) == CaseLeft{20, false, true}, "the most worn case speaks for the load");
    Check(reads({{2, 70}}) == CaseLeft{70, false, true}, "put down, the next one does, and nothing was mended");
    Check(reads({{2, 71}}) == CaseLeft{71, true, true}, "until it is");
    Check(reads({{2, 73}, {3, 72}}) == CaseLeft{72, true, true}, "also when another one is now the most worn");
    Check(reads({{2, 73}, {3, 72}, {4, 30}}) == CaseLeft{30, false, true}, "one that he takes up worse");
    Check(reads({{2, 73}, {3, 72}}) == CaseLeft{72, false, true}, "and puts down again");
    load.Forget();
    Check(!load.percent(), "nobody asks any more");
    Check(reads({{3, 90}}) == CaseLeft{90, false, true}, "what happened meanwhile, nobody saw");
}

}  // namespace

int main() {
    Load();
    CaseWatch watch;
    Check(!watch.WithSpray(100, false, Seen(1, 39)), "nothing before taking the can");
    Check(watch.WithSpray(101, true, {}) == CaseLeft{0, false, true, true}, "a dash is different from an empty case");
    Check(watch.WithSpray(102, true, Seen(1, 0, true)) == CaseLeft{0, false, true}, "0% is a measured case");
    Check(watch.WithSpray(103, true, Seen(1, 22, true))->rises, "a rise is visible");
    Check(!watch.WithSpray(104, false, {}) && watch.WithSpray(105, true, {})->unknown, "putting it away leaves no stale bar");
    Check(!watch.WithSpray(106, false, {}), "still hidden");
    std::uint64_t now = 100000;
    Check(!watch.Follow(now, {}), "a can that points at nothing of his shows nothing");
    Check(!watch.Follow(now, SeenCase{7, {}}), "nor does a case that cannot be read");
    Check(watch.Follow(now, Seen(7, 62)) == CaseLeft{62, false, false}, "a case shows what is left of it");
    now += 250;
    Check(watch.Follow(now, Seen(7, 63)) == CaseLeft{63, true, false}, "and that it rises");
    now += CaseWatch::kRisesMs;
    Check(watch.Follow(now, Seen(7, 63))->rises, "which stays between two whole percents");
    now += 11;
    Check(watch.Follow(now, Seen(7, 63)) == CaseLeft{63, false, false}, "and ends when it does not go on");
    watch.Follow(now, Seen(7, 64));
    Check(watch.Follow(now + 11, Seen(7, 60)) == CaseLeft{60, false, false}, "a case that takes a knock does not rise");
    now += 22;
    Check(watch.Follow(now, Seen(9, 90)) == CaseLeft{90, false, false}, "nor does another case that is better");
    Check(watch.Follow(now, Seen(9, 95, true)) == CaseLeft{95, false, true}, "or the load on him after it");
    now += CaseWatch::kStaysMs;
    Check(watch.Follow(now, {}) == CaseLeft{95, false, true}, "the can turns away, and the last number stays to be read");
    now += 1;
    Check(!watch.Follow(now, {}), "for a moment");
    watch.Follow(now, Seen(9, 50));
    Check(!watch.Follow(now - 5000, {}), "a clock that goes back forgets it");
    std::puts("case left: all passed");
}
