// The memory of what the mod hid from the guns.
#include "ds2/hidden_optics.h"

#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool ok, const char* message) {
    if (ok) return;
    std::fprintf(stderr, "hidden optics: %s\n", message);
    std::exit(1);
}
}  // namespace

int main() {
    ds2::HiddenOptics hidden;
    hidden.Add({100, 2, 37}, 0);
    Check(hidden.size() == 0, "a gun with nothing hidden is not remembered");
    hidden.Add({100, 2, 37}, 0b010);
    hidden.Add({200, 2, 47}, 0b100);
    hidden.Add({100, 4, 37}, 0b001);
    auto guns = hidden.Take();
    Check(guns.size() == 2 && guns[0].first.weapon == 100 && guns[0].second == 0b011, "one gun is remembered once, with all its parts");
    Check(guns[1].first.weapon == 200 && guns[1].second == 0b100, "and the gun that went to its holster is remembered too");
    Check(hidden.size() == 0, "what was taken is given back once");
    hidden.Add({100, 2, 37}, 1);
    hidden.Add({100, 2, 19}, 2);
    Check(hidden.size() == 2, "another model at the same address is another gun");
    for (std::uintptr_t i = 0; i < 100; ++i) hidden.Add({1000 + i, 2, 1}, 1);
    guns = hidden.Take();
    Check(guns.size() == 32 && guns.back().first.weapon == 1099, "it never grows without end, and keeps the last");
    return 0;
}
