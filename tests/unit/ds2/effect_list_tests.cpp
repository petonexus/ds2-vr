// The bench's list of running particle effects: quiet until asked, one effect out at a time, all back at the end.
#include "ds2/effect_list.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "effect list: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    const ds2::EffectId rain{0xAC, 0x40, 0xF7}, birds{0x01, 0x02};
    const auto name = ds2::EffectName(rain);
    Check(name == "ac40f700000000000000000000000000" && ds2::EffectOf(name) == rain, "a name says which effect it is, both ways");
    Check(!ds2::EffectOf("ac40") && !ds2::EffectOf("zz40f700000000000000000000000000"), "half a name and no number are refused");
    ds2::EffectList list;
    Check(!list.Listening(), "nobody listens until the bench asks");
    list.Command("start", 0);
    Check(list.Listening() && list.Runs(rain, 10) && list.Runs(birds, 20) && list.Runs(birds, 30), "listening takes nothing out");
    Check(list.Command("", 50).find("[[\"0102" + std::string(28, '0') + "\", 2, 20], [\"" + name + "\", 1, 40]]") != std::string::npos,
          "the most asked one first, with how often and how long ago");
    list.Command("off " + name, 0);
    Check(!list.Runs(rain, 60) && list.Runs(birds, 60), "one effect goes and the others stay");
    list.Command("on", 0);
    Check(list.Runs(rain, 70), "and comes back");
    list.Command("off all", 0);
    Check(!list.Runs(rain, 80) && !list.Runs(birds, 80), "all can go at once");
    Check(list.Command("off everything", 0).find("false") != std::string::npos && list.Command("of", 0).find("false") != std::string::npos,
          "a word it does not know changes nothing and is said");
    list.Command("stop", 0);
    Check(!list.Listening() && list.Runs(rain, 90), "the end gives everything back");
    const auto began = list.Command("survey", 100);
    Check(began.find(R"("survey": true)") != std::string::npos, "count the original job arguments without opening the effect filter");
    Check(list.Command("off all", 101).find(R"("ok": false)") != std::string::npos, "no change to the scene while counting jobs");
    const auto token = list.active();
    list.Count(token, &rain, 7, 2, true);
    list.Count(token, &rain, 7, 2, true);
    list.Count(token, &rain, 7, 1, false);
    list.Count(token, &rain, 8, 3, false);
    list.Count(token, nullptr, 8, -1, true);
    const auto report = list.Command("stop", 102);
    for (const auto* field : {R"("calls": 5)", R"("running": 3)", R"("one_camera": 1)", R"("two_cameras": 2)",
                              R"("more_cameras": 1)", R"("unknown_cameras": 1)", R"("unkeyed": 1)", R"("same_instance_frame": 2)",
                              R"("also_same_camera_count": 1)"})
        Check(report.find(field) != std::string::npos, field);
    Check(!list.Listening() && report.find(name) == std::string::npos, "stopped and no resource names exported");
    list.Command("survey", 110);
    list.Count(token, &rain, 8, 2, true);
    const auto worker = [&](const void* instance) {
        for (int i = 0; i < 5000; ++i) list.Count(list.active(), instance, i, 2, true);
    };
    std::thread other(worker, &birds);
    worker(&rain);
    other.join();
    const auto next = list.Command("stop", 120);
    Check(next.find(R"("calls": 10000,)") != std::string::npos && next.find(R"("same_instance_frame": 0)") != std::string::npos,
          "independent workers and a late job of the first run cannot mix frames");
    const std::vector<std::array<char, 768>> instances(4096);
    list.Command("survey", 121);
    for (int view = 0; view < 2; ++view)
        for (const auto& instance : instances) list.Count(list.active(), instance.data(), 6, 1, true);
    const auto twice = list.Command("stop", 127);
    Check(twice.find(R"("same_instance_frame": 4096,)") != std::string::npos,
          "a second pass over the same objects is visible even when the two calls are far apart");
    list.Command("survey", 128);
    for (int frame : {27, 28, 27, 28})
        for (const auto& instance : instances) list.Count(list.active(), instance.data(), frame, frame == 27 ? 1 : 2, true);
    const auto overlap = list.Command("stop", 129);
    Check(overlap.find(R"("same_instance_frame": 8192,)") != std::string::npos &&
              overlap.find(R"("also_same_camera_count": 8192,)") != std::string::npos,
          "a worker starting the next frame does not erase an earlier pass still running");
    const std::vector<std::array<char, 1024>> aligned(4096);
    list.Command("survey", 129);
    for (int view = 0; view < 2; ++view)
        for (const auto& instance : aligned) list.Count(list.active(), instance.data(), 1, 2, true);
    const auto spread = list.Command("stop", 130);
    Check(spread.find(R"("same_instance_frame": 4096,)") != std::string::npos, "power-of-two strides spread across the table");
    list.Command("survey", 130);
    const std::vector<std::array<char, 16>> crowd(10000);
    for (const auto& instance : crowd) list.Count(list.active(), instance.data(), 0, 1, true);
    const auto full = list.Command("stop", 130);
    Check(full.find(R"("calls": 10000,)") != std::string::npos && full.find(R"("same_instance_frame": 0,)") != std::string::npos &&
              full.find(R"("untracked": 0,)") == std::string::npos, "a full table reports losses without making up any repeat");
    list.Command("start", 130);
    Check(list.Command("survey", 140).find(R"("ok": false)") != std::string::npos, "a survey does not take over a live filter");
    list.Command("stop", 150);
    std::puts("effect list: all passed");
}
