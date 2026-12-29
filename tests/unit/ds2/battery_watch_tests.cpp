// The battery line of the wrist over a ride: cadence, changes of vehicle, and what the status says afterwards.
#include "ds2/battery_watch.h"

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>

namespace {
void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "battery watch: %s\n", why);
    std::exit(1);
}
bool Has(const std::string& text, std::string_view part) { return text.find(part) != text.npos; }
}  // namespace

int main() {
    using core::BatteryPercent;
    constexpr auto kMissing = core::RideGauge::kMissing;
    Check(BatteryPercent(1500, 1500) == 100 && BatteryPercent(1499, 1500) == 99 && BatteryPercent(750, 1500) == 50, "whole percents, rounded down");
    Check(BatteryPercent(0, 1500) == 0 && BatteryPercent(.01f, 1500) == 1, "zero only when nothing is left, as the map writes it");
    Check(BatteryPercent(1800, 1500) == 120, "a charge past the maximum shows as it is");
    Check(BatteryPercent(1, 0) == kMissing && BatteryPercent(-1, 10) == kMissing && BatteryPercent(1e6f, 1) == kMissing &&
              BatteryPercent(std::numeric_limits<float>::quiet_NaN(), 10) == kMissing &&
              BatteryPercent(10, std::numeric_limits<float>::infinity()) == kMissing, "no number from no number");

    int truck = 0, bike = 0, reads = 0;
    decima::RideBattery battery{.state = decima::BatteryState::Ready, .level = 600, .maximum = 1500};
    ds2::BatteryWatch watch;
    const auto read = [&](const decima::DrivenSample& ride) {
        ++reads;
        auto sample = battery;
        sample.bike = ride.bike;
        return sample;
    };
    const auto follow = [&](std::uint64_t now, std::optional<decima::DrivenSample> ride) { return watch.Follow(now, ride, read); };
    const decima::DrivenSample in_truck{&truck, 1, false, 7}, on_bike{&bike, 1, true, 7};

    Check(!follow(1000, {}).Visible() && !reads, "nothing on foot, and nothing read");
    Check(Has(watch.Json(1000), R"("driving": false, "state": "not driving")") && !Has(watch.Json(1000), "percent"), "the status says so");
    auto gauge = follow(1100, in_truck);
    Check(gauge.percent == 40 && !gauge.charging && !gauge.empty && reads == 1, "the level on entering the cab");
    battery.level = 300;
    battery.charging = true;
    Check(follow(1150, in_truck).percent == 40 && reads == 1, "ten reads a second are enough");
    gauge = follow(1200, in_truck);
    Check(gauge.percent == 20 && gauge.charging && reads == 2, "the level follows, and the charger's flag");
    Check(Has(watch.Json(1250), R"("driving": true, "state": "ready")") && Has(watch.Json(1250), R"("percent": 20, "level": 300, "maximum": 1500)") &&
              Has(watch.Json(1250), R"("vehicle": "truck")") && Has(watch.Json(1250), R"("age_ms": 50)"), "the status gives the source values");
    battery.level = 1500;
    battery.charging = false;
    Check(follow(1210, on_bike).percent == 100 && reads == 3, "another vehicle is read at once");
    Check(Has(watch.Json(1210), R"("vehicle": "motorcycle")"), "and named");
    auto other_driver = on_bike;
    other_driver.driver = 8;
    Check(follow(1211, other_driver).percent == 100 && reads == 4, "another driver too");
    battery.level = 0;
    battery.dead = 9;
    gauge = follow(1400, on_bike);
    Check(gauge.percent == 0 && gauge.empty, "run out");
    battery.level = 150;
    gauge = follow(1500, on_bike);
    Check(gauge.percent == 10 && gauge.empty, "still without power while the wait lasts");
    battery.dead = 0;
    Check(!follow(1600, on_bike).empty, "and back");

    // Any refusal drops the number at once and names itself.
    for (int i = 0; i < static_cast<int>(decima::BatteryState::Ready); ++i) {
        const auto state = static_cast<decima::BatteryState>(i);
        battery = {.state = state, .level = 700, .maximum = 1000};
        const auto now = 2000 + 100 * static_cast<std::uint64_t>(i);
        Check(!follow(now, in_truck).Visible(), "no number from a refused reading");
        const auto text = watch.Json(now);
        Check(Has(text, std::string(R"("state": ")") + ds2::BatteryStatus(state) + "\"") && !Has(text, "percent"), "the reason is in the status");
        for (int j = 0; j < i; ++j)
            Check(ds2::BatteryStatus(state) != std::string_view(ds2::BatteryStatus(static_cast<decima::BatteryState>(j))), "each its own name");
    }
    battery = {.state = decima::BatteryState::Ready, .level = 700, .maximum = 1000};
    Check(follow(5000, in_truck).percent == 70, "back in the cab");
    const auto before = reads;
    Check(!follow(5010, {}).Visible() && reads == before, "leaving the cab, a menu or a load clears it in the same frame");
    Check(Has(watch.Json(9000), R"("driving": false, "state": "ready")") && Has(watch.Json(9000), R"("age_ms": 4000)") &&
              Has(watch.Json(9000), R"("asked_ms": 3990)"), "the last ride stays in the status, with its age");
    battery.level = 100;
    Check(follow(5011, in_truck).percent == 10 && reads == before + 1, "the same vehicle after a load is read afresh");
    Check(follow(4000, in_truck).percent == 10 && reads == before + 2, "a clock that went back reads again");
    watch.Drew();
    Check(Has(watch.Json(5100), R"("frames": 1)"), "frames that showed it are counted");
    return 0;
}
