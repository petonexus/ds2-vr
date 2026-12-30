#include "ds2/wrist_cargo.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

void Check(bool value, const char* what) {
    if (value) return;
    std::fprintf(stderr, "wrist cargo: %s\n", what);
    std::exit(1);
}

int main() {
    const decima::SlotPieces pack{{12, 15}, 2, 6}, left{{15}, 1, 3}, right{{43}, 1, 2}, empty;
    const auto transfer = ds2::WristCargoFrom({pack, left, right}, {55.5f, 121.3f});
    Check(!transfer.pieces[0] && !transfer.pieces[1] && transfer.pieces[2] == 1 &&
          transfer.weight == 55.5f && transfer.capacity == 121.3f,
          "a backpack to left hand transfer cannot hide unrelated right-hand volume or confirmed weight");
    const auto missing = ds2::WristCargoFrom({pack, std::nullopt, empty}, {{}, 121.3f});
    Check(missing.pieces[0] == 2 && !missing.pieces[1] && missing.pieces[2] == 0 &&
          !missing.weight && missing.capacity == 121.3f, "physical counts, known empty, weight and capacity stay independent");
    const auto crossed = ds2::WristCargoFrom({left, std::nullopt, left}, {});
    Check(!crossed.pieces[0] && !crossed.pieces[1] && !crossed.pieces[2], "a missing slot cannot validate a duplicate in others");
    for (float kg : {0.f, 61.1f, 120.f, 150.f})
        Check(!ds2::WristCargoFrom({}, {kg, 120.f}).Gauge(), "weight and capacity alone never imply a native gauge state");

    using enum core::WeightGaugeState;
    const auto gauge = [](float total, float low, float high) {
        return ds2::WristCargoFrom({}, {total, high, low}).Gauge();
    };
    constexpr float low = 57.75f, high = 122.5f;
    Check(gauge(std::nextafter(low, 0.f), low, high) == Normal && gauge(low, low, high) == Warning &&
          gauge(std::nextafter(low, high), low, high) == Warning, "the lower transition is inclusive before decimal formatting");
    Check(gauge(std::nextafter(high, low), low, high) == Warning && gauge(high, low, high) == Over &&
          gauge(std::nextafter(high, 200.f), low, high) == Over, "the upper transition is inclusive before decimal formatting");
    Check(gauge(61.1f, 70.f, 120.f) == Normal && gauge(61.1f, 60.f, 120.f) == Warning &&
          gauge(61.1f, 50.f, 60.f) == Over, "the same load can show all three states");
    Check(gauge(high, high, high) == Over && gauge(high, high + 1, high) == Over, "the upper check takes precedence");
    Check(gauge(0, 0, high) == Warning && gauge(low, -1, high) == Normal && gauge(high, -1, high) == Over,
          "a negative lower limit disables only the lower check, while zero is an active boundary");
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    Check(!gauge(nan, low, high) && !gauge(60, nan, high) && !gauge(60, low, nan) &&
          !gauge(-1, low, high) && !gauge(60, low, 0), "invalid or unavailable fields cannot color the wrist");
    Check(!ds2::WristCargoFrom({}, {{}, high, low}).Gauge() && !ds2::WristCargoFrom({}, {80.f, {}, low}).Gauge(),
          "a lost sample clears any previous alert");
}
