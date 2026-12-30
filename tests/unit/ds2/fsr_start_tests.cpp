#include "ds2/fsr_start.h"

#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "FSR startup: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    ds2::FsrStart startup;
    std::int64_t tick = 100000;
    int samples = 0, forwarded = 0;
    const auto wait = [&](int ms) {
        startup.Original([&] { ++forwarded; tick += 10 * ms; }, [&] { ++samples; return tick; });
    };
    wait(5);
    Check(forwarded == 1 && !samples && startup.Take(false, tick, 10000).empty(), "inactive calls pass through");

    startup.Begin(tick);
    tick += 30;
    startup.Begin(tick);
    wait(501);
    tick += 80;
    wait(5);
    Check(startup.Take(false, tick, 10000) == "FSR startup: end=profile return, span_us=517000, original_calls=2, "
          "before_first_us=3000, first_us=501000, longest_us=501000, total_us=506000",
          "separate the first original call and all original work from the profile lifetime");
    Check(startup.Take(false, tick, 10000).empty() && forwarded == 3 && samples == 4, "one report for the attempt");

    startup.Begin(tick);
    tick += 6220;
    Check(startup.Take(false, tick, 10000) == "FSR startup: end=profile return, span_us=622000, original_calls=0",
          "an interrupted profile with no dispatch must be distinguishable");
    startup.Begin(tick);
    wait(2);
    wait(31);
    Check(startup.Take(true, tick, 10000) == "FSR startup: end=draw inputs, span_us=33000, original_calls=2, "
          "before_first_us=0, first_us=2000, longest_us=31000, total_us=33000", "a later call can take longer");
    startup.Begin(tick);
    wait(20);
    Check(forwarded == 6 && samples == 8 && startup.Take(false, tick, 10000).empty(),
          "no more samples after the first draw with inputs");

    startup = {};
    for (unsigned i = 0; i < ds2::FsrStart::kAttempts + 1; ++i) {
        startup.Begin(tick);
        const auto line = startup.Take(false, tick, 10000);
        Check(line.empty() == (i == ds2::FsrStart::kAttempts), "limit reports when the session keeps yielding");
    }
    startup = {};
    startup.Begin(tick);
    wait(-1);
    Check(forwarded == 7 && startup.Take(false, tick, 10000).empty(), "forward once and discard reversed samples");
    startup.Begin(tick);
    Check(startup.Take(true, tick, 0).empty(), "no duration without a valid time base");
    return 0;
}
