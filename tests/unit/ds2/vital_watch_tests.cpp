#include "ds2/vital_watch.h"

#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool value, const char* what) {
    if (value) return;
    std::fprintf(stderr, "vital watch: %s\n", what);
    std::exit(1);
}
}  // namespace

int main() {
    ds2::VitalWatch watch;
    int actor = 1, other = 2, reads = 0;
    core::Vitals data{100, 90, 60, 94};
    const auto read = [&](const void*) { ++reads; return data; };
    Check(!watch.Follow(1000, nullptr, read).Visible() && !reads, "no work with the watch closed");
    Check(watch.Follow(1010, &actor, read) == data && reads == 1, "opening the watch reads the current player");
    Check(watch.Follow(1109, &actor, read) == data && reads == 1, "a steady wrist reads at most ten times a second");
    data.breath = 20;
    Check(watch.Follow(1110, &actor, read) == data && reads == 2, "the next interval samples a changing gauge");
    data = {};
    Check(!watch.Follow(1210, &actor, read).Visible() && reads == 3, "an invalid read clears all former values");
    data.stamina = 75;
    Check(watch.Follow(1211, &other, read) == data && reads == 4, "a different player never inherits the old snapshot");
    Check(!watch.Follow(1212, nullptr, read).Visible() && reads == 4, "closing or losing the camera immediately forgets");
    Check(watch.Follow(1213, &other, read) == data && reads == 5, "opening again requires new data");
    Check(watch.Follow(1200, &other, read) == data && reads == 6, "a backwards clock cannot keep a future sample");
    data.condition = core::StaminaState::Cold;
    Check(ds2::LevelsJson(data).find("\"stamina_state\": \"cold\"") != std::string::npos, "submitted condition names the actual icon");
    Check(ds2::LevelsJson({}).find("\"stamina_state\": null") != std::string::npos, "an unreadable icon has no fabricated state");
}
