#include "ds2/wrist_cargo.h"

#include <cstdio>
#include <cstdlib>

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
        Check(!ds2::WristCargoFrom({}, {kg, 120.f}).gauge, "weight and capacity alone never imply a native gauge state");
}
