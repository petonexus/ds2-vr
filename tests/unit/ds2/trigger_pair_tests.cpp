#include "ds2/trigger_pair.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
void Check(bool ok, const char* reason) {
    if (ok) return;
    std::fprintf(stderr, "trigger pair: %s\n", reason);
    std::exit(1);
}
}  // namespace

int main() {
    decima::ArmPoseSample before{}, after{};
    before.map.layout = after.map.layout = 55;
    before.hands[1].emplace();
    after.hands[1].emplace();
    before.hands[1]->tips[decima::kIndexFinger].model = {.16f, 0, 0};
    after.hands[1]->tips[decima::kIndexFinger].model = {.14f, 0, 0};
    const decima::Gun gun{1024, 4, 43};
    const auto read = [&] {
        return ds2::ReadTriggerPair({1000, 991, 7, gun, false, false, .9f, .7f, .25f}, before, after);
    };
    const auto current = read();
    Check(current && current->Current(1070, 7, gun), "the same camera, weapon and sample yield one record");
    Check(!current->Current(1070, 6, gun) && !current->Current(1070, 0, gun), "require current player identity");
    Check(!current->Current(1070, 7, {2048, 4, 43}), "two copies of the same model have different triggers");
    Check(!current->Current(1070, 7, {1024, 8, 43}), "reloading is not a shooting state");
    Check(!current->Current(999, 7, gun) && !current->Current(1141, 7, gun), "no future or expired controller input");
    const auto json = current->Json();
    Check(json.find("\"available\": true") != std::string::npos && json.find("\"native_weight\": 0.75") != std::string::npos &&
          json.find("\"native\": {") != std::string::npos && json.find("\"written\": {") != std::string::npos &&
          json.find("\"input_tick\": 991") != std::string::npos && json.find("\"weapon\": 43") != std::string::npos &&
          json.find("\"support\": null") != std::string::npos, "same-tick measurements without inferred contact or a fake left hand");
    after.map.layout = 44;
    Check(!read(), "a different skeleton cannot supply the second half");
    after.map.layout = before.map.layout;
    before.hands[0].emplace();
    after.hands[0].emplace();
    Check(read()->Json().find("\"support\": {") != std::string::npos, "measure the left hand independently");
    after.hands[1]->tips[decima::kIndexFinger].model.y = std::numeric_limits<float>::quiet_NaN();
    Check(!read(), "non-finite distances are not a sample");
    after.hands[1].reset();
    Check(!read(), "a missing index cannot be reported");
}
