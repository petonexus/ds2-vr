#include "ds2/view_path.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cstdio>
#include <mutex>
#include <string>

#include "core/json.h"
#include "ds2/steering.h"
#include "ds2/view_report.h"

namespace ds2 {
namespace {

struct Frame {
    std::int64_t qpc;
    decima::ViewFrustum camera, view;
    std::optional<decima::BodyFrame> body;
    std::uint64_t tick, head;
    std::array<double, 3> eye;
};

constexpr std::size_t kKept = 1024, kAnswered = 150;  // ten seconds at 100 frames a second; what fits in one reply
std::atomic<bool> g_recording = false;
std::atomic<std::uint64_t> g_run = 0;
std::mutex g_lock;
std::array<Frame, kKept> g_frames;
std::uint64_t g_count = 0;  // frames since the start; the newest is number g_count

void Append(std::string& row, double value, int decimals) {
    char text[40];
    row.append(text, static_cast<std::size_t>(std::snprintf(text, sizeof text, "%s%.*f", row.back() == '[' ? "" : ",", decimals, value)));
}

// number, milliseconds, then position, forward and up of the camera, of the view, and of the body if there is one.
std::string Row(std::uint64_t number, const Frame& frame, std::int64_t frequency) {
    std::string row = "[";
    Append(row, static_cast<double>(number), 0);
    Append(row, static_cast<double>(frame.qpc) * 1000 / static_cast<double>(frequency), 2);
    const auto place = [&](const auto& position) { for (const double value : position) Append(row, value, 4); };
    const auto axis = [&](float x, float y, float z) { for (const float value : {x, y, z}) Append(row, value, 5); };
    for (const auto* eyes : {&frame.camera, &frame.view}) {
        place(eyes->position);
        const auto &f = eyes->axis_forward, &u = eyes->axis_up;
        axis(f[0], f[1], f[2]);
        axis(u[0], u[1], u[2]);
    }
    if (const auto& body = frame.body) {
        place(body->position);
        axis(body->forward.x, body->forward.y, body->forward.z);
        axis(body->up.x, body->up.y, body->up.z);
    }
    return row + "]";
}

std::string Frames(std::uint64_t after, bool tracked, bool latest) {
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    const std::lock_guard lock(g_lock);
    const auto oldest = g_count > kKept ? g_count - kKept : 0;
    // Capture the cursor and the samples together. Reading the first 150 frames to get
    // the count and then polling again can miss the model write on a busy frame.
    auto number = latest ? g_count - std::min<std::uint64_t>(g_count, 16) : std::max(after, oldest);
    const auto end = number >= g_count ? g_count : std::min<std::uint64_t>(g_count, number + (tracked ? 64 : kAnswered));
    std::string rows = "[", marks = "[";
    while (number < end) {
        const auto& frame = g_frames[number % kKept];
        if (rows.size() > 1) rows += ',';
        rows += Row(++number, frame, frequency.QuadPart);
        if (tracked) {
            if (marks.size() > 1) marks += ',';
            marks += "[" + std::to_string(frame.tick) + "," + std::to_string(frame.head);
            if (frame.head) for (const auto eye : frame.eye) Append(marks, eye, 4);
            marks += ']';
        }
    }
    core::Json reply;
    reply.Add("ok", true).Add("recording", g_recording.load()).Add("count", g_count).Raw("frames", rows + "]");
    if (tracked) reply.Raw("marks", marks + "]");
    return reply.Text();
}

}  // namespace

std::optional<PathCapture> BeginPathFrame() {
    if (!g_recording.load(std::memory_order_relaxed)) return {};
    const auto run = g_run.load();
    if (!decima::IsMainViewBuilderCall()) return {};
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return PathCapture{run, GetTickCount64(), now.QuadPart, PlayerBody()};
}

void RecordPath(const PathCapture& when, const views::Construction& frame, bool tracked) {
    if (!frame.input) return;
    const bool named = tracked && frame.head && frame.neutral && !frame.stale_head && !frame.fading_head &&
                       views::MatchesOutput(frame) == true;
    const std::lock_guard lock(g_lock);
    if (!g_recording || when.run != g_run) return;
    g_frames[g_count++ % kKept] = {when.qpc, *frame.input, frame.neutral.value_or(*frame.input), when.body,
        when.tick, named ? frame.head : 0, named ? frame.produced->camera.frustum.position : std::array<double, 3>{}};
}

bool PathCommand(std::string_view request, char* answer, std::size_t size) {
    if (request != "path" && !request.starts_with("path ")) return false;
    auto word = request.substr(std::min<std::size_t>(request.size(), 5));
    std::uint64_t after = 0;
    std::string reply;
    if (word == "start") {
        const std::lock_guard lock(g_lock);
        ++g_run;
        g_count = 0;
        g_recording = true;
        reply = R"({"ok": true})";
    } else if (word == "stop") {
        g_recording = false;
        reply = R"({"ok": true})";
    } else {
        const bool tracked = word.starts_with("marks ");
        if (tracked) word.remove_prefix(6);
        const auto read = std::from_chars(word.data(), word.data() + word.size(), after);
        const bool latest = tracked && word == "latest";
        if (latest || (!tracked && word.empty()) || (read.ec == std::errc{} && read.ptr == word.data() + word.size()))
            reply = Frames(after, tracked, latest);
        else reply = R"({"ok": false, "why": "path start, stop, AFTER, marks AFTER or marks latest"})";
    }
    std::snprintf(answer, size, "%s", reply.c_str());
    return true;
}

void StopPath() {
    g_recording = false;
}

}  // namespace ds2
