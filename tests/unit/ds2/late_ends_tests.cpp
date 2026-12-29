// How often and how long the runtime kept a frame, and whether the card still had the mod's own work of the frame before it.
#include "ds2/late_ends.h"

#include <cstdio>
#include <cstdlib>
#include <string>

#include "ds2/qpc.h"

namespace {

void Check(bool ok, const std::string& why) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", why.c_str());
        std::exit(1);
    }
    std::printf("ok: %s\n", why.c_str());
}

std::int64_t Ticks(double ms) { return static_cast<std::int64_t>(ms * static_cast<double>(ds2::QpcFrequency()) / 1000); }

double Of(const std::string& text, const std::string& key) {
    const auto at = text.find("\"" + key + "\": ");
    return at == std::string::npos ? -1 : std::strtod(text.c_str() + at + key.size() + 4, nullptr);
}

constexpr std::int64_t kRefresh = 11'111'111;  // ns

}  // namespace

int main() {
    ds2::LateEnds ends;
    ends.Saw(Ticks(.4), kRefresh, false, 100);
    ends.Saw(Ticks(9), kRefresh, true, 110);
    Check(Of(ends.Json(), "count") == 0 && Of(ends.Json(), "tick_ms") == 0, "less than a refresh is an ordinary frame: " + ends.Json());
    ends.Saw(Ticks(60), kRefresh, false, 200);
    ends.Saw(Ticks(78), kRefresh, false, 300);
    ends.Saw(Ticks(30), kRefresh, true, 400);
    const auto text = ends.Json();
    Check(Of(text, "count") == 3 && Of(text, "ms") > 167.9 && Of(text, "ms") < 168.1 && Of(text, "longest_ms") > 77.9 && Of(text, "tick_ms") == 400,
          "the late ones, with their time together, the longest and when the last one was: " + text);
    Check(Of(text, "card_behind") == 1, "and how many of them the card may have caused");
    ends.Saw(Ticks(60), 0, true, 500);
    Check(Of(ends.Json(), "count") == 3, "without a refresh to measure by nothing is late");
    ends.Reset();
    Check(Of(ends.Json(), "count") == 0 && Of(ends.Json(), "longest_ms") == 0, "a new session starts without them");
}
