#include "ds2/view_path.h"
#include "ds2/view_report.h"
#include "ds2/steering.h"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
void Require(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "view path: %s\n", why);
    std::exit(1);
}

std::string Ask(std::string_view request) {
    char reply[8192]{};
    Require(ds2::PathCommand(request, reply, sizeof reply), "path request recognized");
    return reply;
}
}  // namespace

int main() {
    int rider{}, other{};
    ds2::BoardVisit ride;
    ride.Observe(&rider, 1000);
    const auto first = ride.Current(&rider, 1000);
    ride.Observe(&rider, 1060);
    Require(first && ride.Current(&rider, 1150) == first, "the same local board across consecutive camera updates");
    Require(!ride.Current(&other, 1070) && !ride.Current(&rider, 1059) && !ride.Current(&rider, 1161),
            "other owners, reversed clocks and stale camera evidence cannot certify a ride");
    ride.Observe(nullptr, 1090);
    ride.Observe(&rider, 1090);
    Require(ride.Current(&rider, 1090) != first, "same-tick remount must not renew the old camera");
    const auto second = ride.number;
    ride.Observe(&rider, 1300);
    Require(ride.number != second, "a new sighting after a gap is not continuous riding");
    Ask("path start");
    Require(Ask("path marks 0").find("\"marks\": []") != std::string::npos, "a synchronized camera path starts empty");
    Require(Ask("path marks").find("\"ok\": false") != std::string::npos, "a missing cursor is not a frame number");
    Require(Ask("path marks 1x").find("\"ok\": false") != std::string::npos, "an invalid cursor cannot return old poses");
    ds2::views::Construction frame{};
    frame.builder_calls = 1;
    frame.head = 2186;
    frame.input.emplace().position = {1201, 340, 1.22};
    frame.neutral.emplace().position = {1201, 340, 1.77};
    frame.built.emplace().frustum.position = {1201, 340, .67};
    frame.produced.emplace().camera = *frame.built;
    ds2::PathCapture stamp{1, 2345678, 810, decima::BodyFrame{}};
    ds2::RecordPath(stamp, frame, true);
    Require(Ask("path marks 0").find("[2345678,2186,1201.0000,340.0000,0.6700]") != std::string::npos,
            "same-frame eye and shared arm tick, independent of the neutral view and QPC origin");
    Require(Ask("path 0").find("marks") == std::string::npos, "legacy path rows are unchanged");
    frame.stale_head = true;
    ds2::RecordPath(stamp, frame, true);
    frame.stale_head = false;
    ds2::RecordPath(stamp, frame, false);
    frame.produced->camera.frustum.position[2] = .81;
    ds2::RecordPath(stamp, frame, true);
    Require(Ask("path marks 1").find("[[2345678,0],[2345678,0],[2345678,0]]") != std::string::npos,
            "stale, unverified and replaced camera frames remain in the path without an eye");
    for (int i = 0; i < 18; ++i) {
        frame.produced->camera = *frame.built;
        frame.head = 2300 + i;
        ds2::RecordPath(stamp, frame, true);
    }
    const auto recent = Ask("path marks latest");
    Require(recent.find("\"count\": 22") != std::string::npos && recent.find("\"frames\": [[7,") != std::string::npos &&
            recent.find("[2345678,2301,") == std::string::npos && recent.find("[2345678,2317,") != std::string::npos,
            "the last 16 pairs come from a single read without a scan from frame one");
    Ask("path start");
    ds2::RecordPath(stamp, frame, true);
    Require(Ask("path marks 0").find("\"count\": 0") != std::string::npos, "a producer from before restart cannot append");
    Ask("path stop");
}
