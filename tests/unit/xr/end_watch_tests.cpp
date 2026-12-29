// The look at who holds the end of a frame: a line for a stop, none without one, and no lock that the held thread may own.
// The rules hold on a full processor too, where a short frame can last long and a look can come late: each frame is timed here as
// well, stopping the watch waits for its last line, and a look that came too late gets another try with a longer stop.
#include "xr/end_watch.h"

#include <windows.h>
#include <malloc.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

struct Timed { double inside, around; };  // ms: of the wait in the frame, and of the frame with the calls around it

std::vector<std::string> g_lines;  // the watch writes, and the test reads once it has stopped
std::vector<Timed> g_frames;
double g_inside = 0;

double Now() {
    LARGE_INTEGER now{}, hz{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&hz);
    return static_cast<double>(now.QuadPart) * 1000 / static_cast<double>(hz.QuadPart);
}

void Check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "end watch: %s\n", what);
    for (const auto& line : g_lines) std::fprintf(stderr, "  %s\n", line.c_str());
    for (const auto& frame : g_frames) std::fprintf(stderr, "  a frame of %.1f ms, %.1f ms with the calls\n", frame.inside, frame.around);
    std::exit(1);
}

void Say(const char* line) { g_lines.emplace_back(line); }

// Windows calls this one back while it holds a lock of its own. The room on the stack gives the function a frame pointer.
BOOL CALLBACK Hold(PINIT_ONCE, void* ms, void**) {
    const auto size = static_cast<std::size_t>(reinterpret_cast<std::uintptr_t>(ms));
    auto* const room = static_cast<volatile char*>(_alloca(size * 16));
    room[0] = 1;
    HeapLock(GetProcessHeap());
    const double start = Now();
    WaitForSingleObject(GetCurrentProcess(), static_cast<DWORD>(size));
    g_inside = Now() - start;
    HeapUnlock(GetProcessHeap());
    return room[0] == 1;
}

void Frame(DWORD ms) {
    INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    auto* const watch = xr::EndWatch::current;
    const double start = Now();
    watch->Begin();
    InitOnceExecuteOnce(&once, &Hold, reinterpret_cast<void*>(static_cast<std::uintptr_t>(ms)), nullptr);
    watch->End();
    g_frames.push_back({g_inside, Now() - start});
}

void Start(const wchar_t* choice, const wchar_t* headset) {
    SetEnvironmentVariableW(L"DS2VR_END_WATCH", choice);
    SetEnvironmentVariableW(L"DS2VR_HEADSET", headset);
    xr::StartEndWatch(&Say);
}

// Runs the frames, each list on a thread of its own because VR starts a new one each time. Every line is there when it returns.
void Run(const std::vector<std::vector<DWORD>>& threads) {
    g_lines.clear();
    g_frames.clear();
    Start(nullptr, L"C:\\run");
    Check(xr::EndWatch::current && g_lines.size() == 1, "it does not run in a headset session, or does not say so");
    for (const auto& frames : threads) std::thread([&] { for (const auto ms : frames) Frame(ms); }).join();
    xr::StopEndWatch();
    Check(!xr::EndWatch::current, "it does not stop");
    g_lines.erase(g_lines.begin());
    const auto stops = std::ranges::count_if(g_frames, [](const Timed& frame) { return frame.around >= 80; });
    Check(static_cast<std::ptrdiff_t>(g_lines.size()) <= stops, "more lines than frames of 80 ms");
}

// The line of this frame: its time, and the way out of the callback up to the frame.
bool Tells(const std::string& line, const Timed& frame) {
    int took = 0, after = 0;
    if (sscanf_s(line.c_str(), "end watch: xrEndFrame took %d ms; after %d ms", &took, &after) != 2) return false;
    const auto first = line.find("end_watch_tests.exe"), windows = line.find("ntdll.dll", first);
    return after >= 80 && took >= frame.inside - 1 && took <= frame.around + 1 && line.find("in ntdll.dll") != std::string::npos &&
           first != std::string::npos && windows != std::string::npos && line.find("end_watch_tests.exe", windows) != std::string::npos;
}

bool Told() {
    return g_lines.size() == 2 && g_frames.size() == 2 && Tells(g_lines[0], g_frames[0]) && Tells(g_lines[1], g_frames[1]);
}

}  // namespace

int main() {
    Start(nullptr, nullptr);
    Check(!xr::EndWatch::current, "it runs without a headset session");
    Start(L"0", L"C:\\run");
    Check(!xr::EndWatch::current, "the switch does not leave it out");

    Run({std::vector<DWORD>(20, 10)});  // quick frames, which are no stop

    // A look that takes a lock stands still here for good.
    for (DWORD ms = 130; ms <= 1040 && !Told(); ms *= 2) Run({{ms}, {ms + ms / 2}});
    Check(Told(), "no try gave each of two stops its line, with its time and who waits");
    for (const auto& line : g_lines) std::puts(line.c_str());

    Start(L"1", nullptr);
    Check(xr::EndWatch::current, "the switch does not start it");
    xr::StopEndWatch();
    std::puts("end watch ok");
}
