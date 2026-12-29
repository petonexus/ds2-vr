#include "ds2/hook_time.h"

#include <cstdio>
#include <string_view>

#include "core/json.h"
#include "ds2/qpc.h"

namespace ds2 {
namespace {

constexpr const char* kNames[] = {"SourceSet", "RecordProducer", "CameraState", "ViewContext", "ToneMap", "Colorize",
                                  "HazeBlend", "Interface", "CullHistory", "CullRefresh", "DlssConstants", "DlssEvaluate", "DlssTags",
                                  "Show"};
static_assert(std::size(kNames) == static_cast<std::size_t>(Timed::Count));

}  // namespace

std::string HookTimes() {
    LARGE_INTEGER rate{};
    QueryPerformanceFrequency(&rate);
    const double us = 1e6 / static_cast<double>(rate.QuadPart);
    core::Json out;
    for (std::size_t hook = 0; hook < std::size(kNames); ++hook) {
        const auto& tally = HookTallies()[hook];
        const auto calls = tally.calls.load();
        const double all = static_cast<double>(tally.ticks.load()) * us;
        out.Raw(kNames[hook], core::Json().Add("calls", calls).Add("us", all).Add("mean_us", calls ? all / calls : 0.0)
                                  .Add("longest_us", static_cast<double>(tally.longest.load()) * us).Text());
    }
    return out.Text();
}

void ResetHookTimes() {
    for (auto& tally : HookTallies()) tally.calls = 0, tally.ticks = 0, tally.longest = 0;
}

bool TimeCommand(const char* request, char* answer, std::size_t size) {
    const std::string_view text(request);
    if (text != "time" && text != "time reset") return false;
    if (text == "time reset") ResetHookTimes();
    std::snprintf(answer, size, "%s", core::Json().Add("ok", true).Raw("hooks", HookTimes()).Text().c_str());
    return true;
}

}  // namespace ds2
