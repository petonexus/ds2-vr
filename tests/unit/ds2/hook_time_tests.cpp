// What the mod's hooks cost: their own work, without the game's, in calls, all, average and longest.
#include "ds2/hook_time.h"

#include <cstdio>
#include <cstdlib>
#include <string>

#include "ds2/qpc.h"

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "hook time: %s\n", why.c_str());
    std::exit(1);
}

// Busy for about `us` microseconds.
void Spend(double us) {
    LARGE_INTEGER rate{};
    QueryPerformanceFrequency(&rate);
    const auto until = ds2::QpcTicks() + static_cast<std::int64_t>(us * rate.QuadPart / 1e6);
    while (ds2::QpcTicks() < until) {
    }
}

double Field(const std::string& report, const char* hook, const char* key) {
    const auto at = report.find(std::string("\"") + hook + "\": {");
    if (at == std::string::npos) return -1;
    const auto end = report.find('}', at);
    const auto part = report.substr(at, end - at + 1), name = std::string("\"") + key + "\": ";
    const auto value = part.find(name);
    return value == std::string::npos ? -1 : std::strtod(part.c_str() + value + name.size(), nullptr);
}

}  // namespace

int main() {
    ds2::ResetHookTimes();
    for (int call = 0; call < 2; ++call) {
        ds2::HookTimer timer(ds2::Timed::Show);
        Spend(call ? 3000 : 1000);
        timer.Aside([] { Spend(5000); });  // the game's own function inside the hook
    }
    const auto report = ds2::HookTimes();
    Check(Field(report, "Show", "calls") == 2, "each call is counted: " + report);
    Check(Field(report, "Show", "us") > 3800 && Field(report, "Show", "us") < 6000,
          "the mod's own work is timed, and the game's left out: " + report);
    Check(Field(report, "Show", "mean_us") > 1900 && Field(report, "Show", "mean_us") < 3000, "with its average: " + report);
    Check(Field(report, "Show", "longest_us") > 2800 && Field(report, "Show", "longest_us") < 4500, "and its longest: " + report);
    Check(Field(report, "SourceSet", "calls") == 0, "a hook not called says so: " + report);

    char answer[4096];
    Check(ds2::TimeCommand("time reset", answer, sizeof answer) && Field(ds2::HookTimes(), "Show", "calls") == 0,
          "time reset starts again from nothing");
    Check(ds2::TimeCommand("time", answer, sizeof answer) && std::string(answer).find("\"SourceSet\"") != std::string::npos,
          std::string("time answers with every hook: ") + answer);
    Check(!ds2::TimeCommand("timer", answer, sizeof answer), "and nothing else is its");
    Check(ds2::TimeCommand("time card start", answer, sizeof answer) && std::string(answer).find(R"("capturing": true)") != std::string::npos,
          "a card window starts independently of the hook averages");
    Check(ds2::TimeCommand("time card start", answer, sizeof answer) && std::string(answer).find(R"("ok": false)") != std::string::npos,
          "a second observer cannot replace the active sample");
    Check(ds2::TimeCommand("time card stop", answer, sizeof answer) && std::string(answer).find(R"("capturing": false)") != std::string::npos,
          "close the window without waiting for a GPU");
    Check(ds2::TimeCommand("time card", answer, sizeof answer) && Field(answer, "game", "issued") == 0 && Field(answer, "eyes", "issued") == 0,
          "an empty window has no game or headset samples");
    Check(!ds2::TimeCommand("time card guess", answer, sizeof answer), "an unknown timing command is left alone");
    std::puts("hook time: all passed");
}
