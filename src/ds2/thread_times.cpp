#include "ds2/thread_times.h"

#include <windows.h>

#include <intrin.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string_view>
#include <utility>
#include <vector>

#include "core/json.h"
#include "ds2/pair_load.h"
#include "ds2/qpc.h"

namespace ds2 {
namespace {

// The name that the game gave the thread, or where it began: module+offset.
std::string NameOf(HANDLE thread) {
    std::string name;
    if (PWSTR given = nullptr; SUCCEEDED(GetThreadDescription(thread, &given))) {
        for (const wchar_t* at = given; at && *at; ++at) name += *at >= 32 && *at < 127 ? static_cast<char>(*at) : '?';
        LocalFree(given);
    }
    if (!name.empty()) return name;
    using Query = LONG(WINAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    static const auto query = reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread"));
    void* start = nullptr;
    constexpr int kStartAddress = 9;
    if (!query || query(thread, kStartAddress, &start, sizeof(start), nullptr) < 0) return "?";
    HMODULE module = nullptr;
    wchar_t path[MAX_PATH]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<const wchar_t*>(start), &module) ||
        !GetModuleFileNameW(module, path, MAX_PATH)) return "?";
    char offset[24];
    std::snprintf(offset, sizeof(offset), "+0x%llx", static_cast<unsigned long long>(static_cast<char*>(start) - reinterpret_cast<char*>(module)));
    return std::filesystem::path(path).filename().string() + offset;
}

bool CyclesOf(void* thread, std::uint64_t& had) {
    ULONG64 cycles = 0;
    if (!QueryThreadCycleTime(thread, &cycles)) return false;
    had = cycles;
    return true;
}

}  // namespace

ThreadTimes::ThreadTimes() : clocks_{&QpcTicks, [] { return static_cast<std::uint64_t>(__rdtsc()); }, &CyclesOf} {}

ThreadTimes::~ThreadTimes() {
    for (auto& [id, thread] : threads_) CloseHandle(thread.handle);
}

// Windows lists the threads of every program at once. Once is enough: the game starts its workers before the headset opens.
void ThreadTimes::Look() {
    const auto list = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (list == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 entry{sizeof(entry)};
    const auto process = GetCurrentProcessId();
    for (BOOL more = Thread32First(list, &entry); more; more = Thread32Next(list, &entry)) {
        if (entry.th32OwnerProcessID != process) continue;
        const auto handle = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ThreadID);
        if (!handle) continue;
        std::uint64_t cycles = 0;
        clocks_.cycles(handle, cycles);
        threads_[entry.th32ThreadID] = {handle, cycles, NameOf(handle)};
    }
    CloseHandle(list);
}

std::string ThreadTimes::Json(std::uint64_t apart) {
    const std::lock_guard lock(lock_);
    const auto now = clocks_.ticks();
    const auto clock = clocks_.clock();
    const double ms = static_cast<double>(now - at_) * 1e3 / static_cast<double>(QpcFrequency());
    if (at_ && ms < static_cast<double>(apart)) return text_;
    std::vector<std::pair<double, unsigned>> busy;
    double cores = 0;
    for (auto& [id, thread] : threads_) {
        std::uint64_t cycles = 0;
        if (!clocks_.cycles(thread.handle, cycles)) continue;
        // Windows counts these on the processor's constant clock, as pair_load does.
        const double share = static_cast<double>(cycles - std::exchange(thread.cycles, cycles)) / static_cast<double>(std::max<std::uint64_t>(clock - clock_, 1));
        cores += share;
        busy.emplace_back(share, id);
    }
    const auto most = std::min<std::size_t>(busy.size(), 12);
    std::partial_sort(busy.begin(), busy.begin() + static_cast<std::ptrdiff_t>(most), busy.end(), std::greater{});
    std::string rows = "[";
    for (std::size_t i = 0; i < most; ++i) {
        const auto [share, id] = busy[i];
        const auto& load = GamePairLoad();
        const auto name = id == load.camera_thread() ? "camera " : id == load.showing_thread() ? "present " : "";
        char percent[24];
        std::snprintf(percent, sizeof(percent), "%.1f", 100 * share);
        rows += (rows.size() > 1 ? ",[" : "[") + std::to_string(id) + "," + core::JsonText(name + threads_[id].name) + "," + percent + "]";
    }
    if (at_) text_ = core::Json().Add("ms", ms).Add("cores", cores).Add("threads", threads_.size()).Raw("busiest", rows + "]").Text();
    at_ = now, clock_ = clock;
    if (!std::exchange(looked_, true)) Look();
    return text_;
}

bool ThreadsCommand(const char* request, char* answer, std::size_t size) {
    if (std::string_view(request) != "threads") return false;
    static ThreadTimes threads;
    std::snprintf(answer, size, "%s", core::Json().Add("ok", true).Raw("threads", threads.Json()).Text().c_str());
    return true;
}

}  // namespace ds2
