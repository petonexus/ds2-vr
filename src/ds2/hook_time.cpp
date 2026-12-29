#include "ds2/hook_time.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <mutex>
#include <string_view>
#include <vector>

#include "core/json.h"
#include "ds2/qpc.h"
#include "render/card_steps.h"

namespace ds2 {
namespace {

constexpr const char* kNames[] = {"SourceSet", "RecordProducer", "CameraState", "ViewContext", "ToneMap", "Colorize",
                                  "HazeBlend", "Interface", "CullHistory", "CullRefresh", "DlssConstants", "DlssEvaluate", "DlssTags",
                                  "Show"};
static_assert(std::size(kNames) == static_cast<std::size_t>(Timed::Count));

std::string Times(std::vector<float>& values) {
    std::ranges::sort(values);
    const auto n = values.size();
    const auto at = [&](std::size_t percent) { return static_cast<std::uint64_t>(values[n * percent / 100] + .5f); };
    core::Json report;
    report.Add("lists", n).Add("low_us", at(10)).Add("median_us", at(50)).Add("max_us", static_cast<std::uint64_t>(values.back() + .5f));
    if (n >= 20) report.Add("p95_us", at(95));
    if (n >= 100) report.Add("p99_us", at(99));
    return report.Text();
}

// Repeated marks (for example one DLSS call per eye) belong to one list. Use the
// whole cost for that list and never add times from independent queues.
std::string Window(render::CardSteps::Measurement sample, bool eyes) {
    std::map<std::string_view, std::vector<float>> times;
    std::ranges::stable_sort(sample.rows, std::greater{}, &render::CardSteps::TimedList::total_us);
    std::string slowest = "[";
    std::size_t kept = 0;
    for (const auto& row : sample.rows) {
        std::map<std::string_view, float> totals;
        for (UINT i = 0; i < row.count; ++i) totals[row.names[i]] += row.us[i];
        times["all"].push_back(row.total_us);
        if (eyes) times[row.generated ? "generated" : "plain"].push_back(row.total_us);
        for (const auto& [key, us] : totals) times[key].push_back(us);
        if (kept++ >= 16) continue;
        core::Json steps;
        for (const auto& [key, us] : totals) steps.Add(key, static_cast<std::uint64_t>(us + .5f));
        if (kept > 1) slowest += ",";
        slowest += core::Json().Add("draw_qpc", row.draw_qpc).Add("generated", row.generated)
                       .Add("total_us", static_cast<std::uint64_t>(row.total_us + .5f)).Raw("steps_us", steps.Text()).Text();
    }
    core::Json steps;
    for (auto& [key, values] : times) steps.Raw(key, Times(values));
    return core::Json().Add("run", sample.run).Add("issued", sample.issued).Add("pending", sample.issued - sample.read)
        .Add("invalid", sample.invalid).Add("missed", sample.missed).Add("valid", sample.rows.size())
        .Raw("steps", steps.Text()).Raw("slowest", slowest + "]").Text();
}

std::mutex g_card_commands;

std::string CardCommand(std::string_view text) {
    static std::uint64_t run = 0;
    const std::lock_guard lock(g_card_commands);
    auto& game = render::GameSteps();
    auto& eyes = render::OwnSteps();
    if (text == "time card start") {
        if (game.capturing() || eyes.capturing()) return R"({"ok": false, "why": "card sample already active"})";
        game.StartSample(++run);
        eyes.StartSample(run);
    } else if (text == "time card stop") {
        game.StopSample();
        eyes.StopSample();
    }
    core::Json result;
    result.Add("ok", true).Add("run", run).Add("capturing", game.capturing() || eyes.capturing());
    if (text == "time card") result.Raw("game", Window(game.Sample(), false)).Raw("eyes", Window(eyes.Sample(), true));
    return result.Text();
}

}  // namespace

void CancelCardSample() {
    const std::lock_guard lock(g_card_commands);
    render::GameSteps().CancelSample();
    render::OwnSteps().CancelSample();
}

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
    if (text == "time card start" || text == "time card stop" || text == "time card") {
        const auto response = CardCommand(text);
        std::snprintf(answer, size, "%s", response.size() < size ? response.c_str() : R"({"ok": false, "why": "card sample too long"})");
        return true;
    }
    if (text != "time" && text != "time reset") return false;
    if (text == "time reset") ResetHookTimes();
    std::snprintf(answer, size, "%s", core::Json().Add("ok", true).Raw("hooks", HookTimes()).Text().c_str());
    return true;
}

}  // namespace ds2
