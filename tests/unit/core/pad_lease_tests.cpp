#include "core/pad_lease.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "%s\n", what);
    std::exit(1);
}

}  // namespace

int main() {
    using core::PadSticks;
    core::PadLease lease;
    constexpr PadSticks idle, sample{{20000, -30000}, {27000, -32000}};
    constexpr PadSticks physical{{-32768, -32768}, {100, 200}};
    constexpr int left_dead_zone = 7849, right_dead_zone = 8689;
    const auto merge = [&](std::uint64_t now, PadSticks supplied = {}) {
        return lease.Merge(now, supplied, left_dead_zone, right_dead_zone);
    };

    Check(!lease.Begin(1000, 0) && !lease.Begin(1000, core::PadLease::max_duration + 1),
          "time outside the development window is refused");
    const auto first = lease.Begin(1000, 4000);
    Check(first && lease.InUse(1000) && !lease.Fresh(1000) && merge(1000, physical) == physical,
          "an XR window starts present and neutral without overwriting physical input");
    Check(!lease.Begin(1001, 4000) && !lease.Sample(first + 1, 1001, {1001, sample}),
          "another attachment cannot replace the XR window or send it a sample");
    Check(!lease.Sample(first, 1001, {1002, sample}) && !lease.Sample(first, 1200, {999, sample}),
          "future, stale, and pre-lease timestamps are refused");
    Check(lease.Sample(first, 1050, {1040, sample}) && merge(1050) == sample,
          "a fresh sample exposes both axes of both sticks");
    Check(merge(1050, physical) == PadSticks{physical.left, sample.right},
          "an engaged physical stick wins without blocking the other XR stick");
    Check(!lease.Sample(first, 1050, {1039, {}}) && merge(1050) == sample,
          "arriving out of order cannot replace newer input");
    Check(lease.Fresh(1189) && merge(1189) == sample && !lease.Fresh(1190) &&
          lease.InUse(1190) && merge(1190, physical) == physical,
          "stale axes release while the leased controller stays present");
    Check(lease.Sample(first, 1200, {1200, sample}) && lease.Sample(first, 1201, {1201, {}}) &&
          merge(1201, physical) == physical,
          "an explicit neutral sample releases axes before the stale deadline");
    Check(!lease.End(first + 1, 1202) && lease.End(first, 1202) && !lease.InUse(1202),
          "only the current holder can end the window");
    const auto second = lease.Begin(1300, 10);
    Check(second && second != first && !lease.Sample(first, 1300, {1300, sample}) &&
          lease.Sample(second, 1300, {1300, sample}),
          "a previous holder cannot write into a replacement window");
    const core::PadKeys keys{core::kPadA | core::kPadStart, 10, 255};
    Check(lease.Sample(second, 1301, {1301, {}, keys}) && lease.Keys(1301) == keys && lease.Keys(1311) == core::PadKeys{},
          "held keys let go with the lease");
    Check(lease.Sample(second, 1302, {1302, {}}) && lease.Keys(1302) == core::PadKeys{}, "the next sample releases a key");
    Check(lease.InUse(1311) && !lease.InUse(1312) && merge(1312) == idle && !lease.Sample(second, 1312, {1312, sample}),
          "a sample renews the lease, which then expires independently of sample freshness");
    Check(lease.Begin(1400, 100) != 0, "an expired window can be replaced");
    lease.Cancel();
    Check(!lease.InUse(1401), "an emergency cancel leaves no lease");
}
