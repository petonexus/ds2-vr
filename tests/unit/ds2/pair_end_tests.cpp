#include "ds2/lens_gap.h"
#include "ds2/pair_end.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "pair end: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    decima::ViewFrustum first{};
    first.near_plane = 0.2f;
    first.far_plane = 1000;
    first.top = 0.084f;
    first.bottom = -0.084f;
    first.right = 0.2f;
    first.left = -0.2f;
    Check(ds2::DescribeLensGap(first, first).find("zoom 1.000000") != std::string::npos, "the gap tells the zoom");
    auto planes = first;
    for (float* edge : {&planes.top, &planes.bottom, &planes.left, &planes.right}) *edge *= 2;
    planes.near_plane = 0.1f;
    const auto gap = ds2::DescribeLensGap(planes, first);
    Check(gap.find("zoom 2.000000") != std::string::npos && gap.find("near 0.200000003 to 0.100000001") != std::string::npos,
          "the gap tells the zoom and the planes");
    ds2::CancelNote head, pair;
    Check(ds2::DescribeEnd(head, pair, "").empty(), "nothing has ended yet");
    head.Set("the lens changed");
    Check(ds2::DescribeEnd(head, pair, "").find("pair") == std::string::npos, "a lease that ended alone is no pair that ended");
    head = {};
    head.Set("the lens changed");
    pair.Set("the camera no longer takes the headset's head");
    const auto line = ds2::DescribeEnd(head, pair, "zoom 0.500");
    Check(line.find("the lens changed") != std::string::npos && line.find("headset's head") != std::string::npos &&
              line.find("zoom 0.500") != std::string::npos, "the line names the lease, the pair and the lens");
    // The probe writes it as a string of its own JSON and the session reads it back.
    const auto answer = core::Json().Add("ok", true).Add("ended", line).Add("why", "waiting for matching native single views").Text();
    ds2::PairEnd seen;
    Check(seen.Observe(answer) == line && seen.last() == line, "the first line is new");
    Check(seen.Observe(answer).empty(), "the same line is not new again");
    Check(seen.Observe(R"({"ok": true, "requested": true})").empty() && seen.last() == line, "a short answer keeps the last line");
    pair.Set("the viewport changed unexpectedly");
    const auto next = ds2::DescribeEnd(head, pair, "");
    Check(next != line && seen.Observe(core::Json().Add("ended", next).Text()) == next, "a later end is new, though the lease's is the same");
}
