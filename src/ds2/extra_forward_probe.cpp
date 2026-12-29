#include "ds2/extra_forward_probe.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>

#include "core/json.h"
#include "decima/haze.h"
#include "decima/memory.h"
#include "ds2/find.h"
#include "ds2/pair_load.h"

namespace ds2 {
namespace {

ExtraForwardLog g_log;
std::atomic<bool> g_hooked = false;

// The frame the game is in, by the counter that its haze compares with.
std::optional<std::uint32_t> GameFrame() {
    const auto* counter = decima::haze::FrameCounter(GetModuleHandleW(nullptr));
    std::uint32_t frame = 0;
    if (!counter || !decima::ReadMemory(reinterpret_cast<std::uintptr_t>(counter), frame)) return {};
    return frame;
}

// Jobs can overlap. Record the input in arrival order, then time the original without holding any lock.
std::uint64_t OnDraw(live::Original<decima::DownscaledForwardDraw>& original, void* renderer, void* view, void* gpu, void* arg4,
                     void* arg5, void* arg6, void* arg7, void* arg8, const void* items, std::uint64_t count, void* arg11,
                     void* arg12) {
    const auto run = [&] { return original(renderer, view, gpu, arg4, arg5, arg6, arg7, arg8, items, count, arg11, arg12); };
    const auto token = g_log.active();
    if (!token) return run();
    const auto reading = QpcTicks();
    // The count is an int in a slot of eight, whose upper half the caller leaves as it was.
    const auto draw = decima::ReadExtraForwardDraw(renderer, view, items, static_cast<std::int32_t>(count));
    g_log.Note(GameFrame(), draw, token);
    const auto before = ThreadStamp::Now();
    const auto answer = run();
    const auto after = ThreadStamp::Now();
    const auto micros = [](std::int64_t ticks) {
        return static_cast<std::uint64_t>(static_cast<double>(std::max<std::int64_t>(0, ticks)) * 1e6 / static_cast<double>(QpcFrequency()));
    };
    g_log.Finish(token, draw, micros(after.at - before.at), after.CpuMicrosSince(before), micros(before.at - reading));
    return answer;
}

void AddFrame(core::Json& json, std::optional<std::uint32_t> number) {
    if (number) json.Add("frame", *number);
    else json.Raw("frame", "null");
}

}  // namespace

void ExtraForwardLog::Reset() {
    costs_ = {};
    calls_ = frames_ = with_extra_ = 0;
    recent_.clear();
}

void ExtraForwardLog::Clear() {
    const std::lock_guard lock(lock_);
    active_ = 0;
    Reset();
}

std::uint64_t ExtraForwardLog::Start() {
    const std::lock_guard lock(lock_);
    Reset();
    recent_.reserve(kFrames);
    active_ = ++run_;
    return run_;
}

void ExtraForwardLog::Stop() {
    const std::lock_guard lock(lock_);
    active_ = 0;
}

void ExtraForwardLog::Note(std::optional<std::uint32_t> frame, const decima::ExtraForwardDraw& draw, std::uint64_t token) {
    const std::lock_guard lock(lock_);
    if (token != active()) return;
    ++calls_;
    // A view that is not read, or does not come after the one before, cannot be of the same frame, whatever the counter says.
    const bool joins = !recent_.empty() && recent_.back().number == frame && recent_.back().count < kViews &&
                       recent_.back().views[recent_.back().count - 1].view < draw.view;
    if (!joins) {
        if (recent_.size() == kFrames) recent_.erase(recent_.begin());
        recent_.push_back({frame, {}, 0, false});
        ++frames_;
    }
    auto& current = recent_.back();
    current.views[current.count++] = draw;
    if (draw.extra > 0 && !current.extra) {
        current.extra = true;
        ++with_extra_;
    }
}

void ExtraForwardLog::Finish(std::uint64_t token, const decima::ExtraForwardDraw& draw, std::uint64_t wall_us,
                             std::optional<std::uint64_t> cpu_us, std::uint64_t probe_us) {
    const std::lock_guard lock(lock_);
    if (!token || token != active()) return;
    auto& cost = costs_[draw.view < 0 ? 3u : std::min(2u, static_cast<unsigned>(draw.view))];
    ++cost.completed;
    cost.items += draw.items;
    cost.half += draw.half;
    cost.quarter += draw.quarter;
    cost.extra += draw.extra;
    cost.unread += draw.unread;
    cost.wall += wall_us;
    cost.longest = std::max(cost.longest, wall_us);
    if (cpu_us) cost.cpu += *cpu_us, ++cost.samples;
    cost.probe += probe_us;
}

std::string ExtraForwardLog::Json(bool armed, std::optional<std::uint32_t> now) const {
    const std::lock_guard lock(lock_);
    std::string recent = "[";
    for (const auto& frame : recent_) {
        std::string views = "[";
        for (std::size_t i = 0; i < frame.count; ++i) {
            const auto& draw = frame.views[i];
            views += (i ? ", " : "") + core::Json()
                                           .Add("view", draw.view)
                                           .Add("items", draw.items)
                                           .Add("half", draw.half)
                                           .Add("quarter", draw.quarter)
                                           .Add("extra", draw.extra)
                                           .Add("unread", draw.unread)
                                           .Add("width", draw.width)
                                           .Add("height", draw.height)
                                           .Text();
        }
        core::Json one;
        AddFrame(one, frame.number);
        recent += (recent.size() > 1 ? ", " : "") + one.Raw("views", views + "]").Text();
    }
    core::Json json;
    json.Add("ok", true).Add("armed", armed);
    AddFrame(json, now);
    core::Json totals;
    constexpr std::array labels{"view_0", "view_1", "other_views", "unknown"};
    bool timed = false;
    for (std::size_t i = 0; i < costs_.size(); ++i) {
        const auto& cost = costs_[i];
        if (!cost.completed) continue;
        timed = true;
        totals.Raw(labels[i], core::Json().Add("completed", cost.completed).Add("items", cost.items).Add("half", cost.half)
                       .Add("quarter", cost.quarter).Add("extra", cost.extra).Add("unread", cost.unread)
                       .Add("wall_us", cost.wall).Add("longest_us", cost.longest).Add("cpu_us", cost.cpu)
                       .Add("cpu_samples", cost.samples).Add("probe_us", cost.probe).Text());
    }
    if (timed) json.Raw("draw_jobs", totals.Text());
    return json.Add("frames", frames_).Add("calls", calls_).Add("with_extra", with_extra_).Raw("recent", recent + "]").Text();
}

void StartExtraForwardProbe(const live::Host& host) {
    g_log.Clear();
    void* place = Find(host, decima::kDownscaledForwardDraw);
    g_hooked = place && live::Hook<OnDraw>::Set(host, place);
    if (!g_hooked) host.log("downscaled forward draw: not recorded, tech29 says nothing");
}

void StopExtraForwardProbe() { g_log.Stop(); }

bool ExtraForwardCommand(std::string_view request, char* answer, std::size_t size) {
    if (request != "tech29" && request != "tech29 start" && request != "tech29 stop") return false;
    std::string text;
    if (!g_hooked) {
        text = core::Json().Add("ok", false).Add("why", "this build has no function that draws the downscaled forward items").Text();
    } else {
        if (request == "tech29 start") g_log.Start();
        else if (request == "tech29 stop") g_log.Stop();
        text = g_log.Json(g_log.active() != 0, GameFrame());
    }
    std::snprintf(answer, size, "%s", text.c_str());
    return true;
}

}  // namespace ds2
