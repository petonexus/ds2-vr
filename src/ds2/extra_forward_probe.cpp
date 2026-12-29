#include "ds2/extra_forward_probe.h"

#include <windows.h>

#include <atomic>
#include <cstdio>

#include "core/json.h"
#include "decima/haze.h"
#include "decima/memory.h"
#include "ds2/find.h"

namespace ds2 {
namespace {

ExtraForwardLog g_log;
std::atomic<bool> g_hooked = false, g_armed = false;

// The frame the game is in, by the counter that its haze compares with.
std::optional<std::uint32_t> GameFrame() {
    const auto* counter = decima::haze::FrameCounter(GetModuleHandleW(nullptr));
    std::uint32_t frame = 0;
    if (!counter || !decima::ReadMemory(reinterpret_cast<std::uintptr_t>(counter), frame)) return {};
    return frame;
}

// The game calls this from a job, once for each view that has items, and may do so from any thread. Only the read comes before
// its work, and the answer is the game's own.
std::uint64_t OnDraw(live::Original<decima::DownscaledForwardDraw>& original, void* renderer, void* view, void* gpu, void* arg4,
                     void* arg5, void* arg6, void* arg7, void* arg8, const void* items, std::uint64_t count, void* arg11,
                     void* arg12) {
    if (g_armed.load(std::memory_order_relaxed)) {
        // The count is an int in a slot of eight, whose upper half the caller leaves as it was.
        g_log.Note(GameFrame(), decima::ReadExtraForwardDraw(renderer, view, items, static_cast<std::int32_t>(count)));
    }
    return original(renderer, view, gpu, arg4, arg5, arg6, arg7, arg8, items, count, arg11, arg12);
}

void AddFrame(core::Json& json, std::optional<std::uint32_t> number) {
    if (number) json.Add("frame", *number);
    else json.Raw("frame", "null");
}

}  // namespace

void ExtraForwardLog::Clear() {
    const std::lock_guard lock(lock_);
    calls_ = frames_ = with_extra_ = 0;
    recent_.clear();
}

void ExtraForwardLog::Note(std::optional<std::uint32_t> frame, const decima::ExtraForwardDraw& draw) {
    const std::lock_guard lock(lock_);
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
    return json.Add("frames", frames_).Add("calls", calls_).Add("with_extra", with_extra_).Raw("recent", recent + "]").Text();
}

void StartExtraForwardProbe(const live::Host& host) {
    g_armed = false;
    void* place = Find(host, decima::kDownscaledForwardDraw);
    g_hooked = place && live::Hook<OnDraw>::Set(host, place);
    // Only when asked: it reads each view's items every frame, which is no cost to leave running in a player's game.
    if (!g_hooked) host.log("downscaled forward draw: not recorded, tech29 says nothing");
}

void StopExtraForwardProbe() { g_armed = false; }

bool ExtraForwardCommand(std::string_view request, char* answer, std::size_t size) {
    if (request != "tech29" && request != "tech29 start" && request != "tech29 stop") return false;
    std::string text;
    if (!g_hooked) {
        text = core::Json().Add("ok", false).Add("why", "this build has no function that draws the downscaled forward items").Text();
    } else {
        if (request == "tech29 start") {
            g_log.Clear();
            g_armed = true;
        } else if (request == "tech29 stop") {
            g_armed = false;
        }
        text = g_log.Json(g_armed, GameFrame());
    }
    std::snprintf(answer, size, "%s", text.c_str());
    return true;
}

}  // namespace ds2
