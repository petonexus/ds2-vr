// Once xrEndFrame has lasted 80 ms, one look at where its thread waits, and one line in the log with the modules on its stack.
// It is compiled by itself, so that the DLL of the players, which never starts it, does not link it.
#include "xr/end_watch.h"

#include <windows.h>
#include <intrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <new>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace xr {
namespace {

constexpr double kLong = 80, kIdle = 40, kGiveUp = 2000;  // ms
constexpr int kLines = 300, kDepth = 64, kNames = 12;

std::int64_t Now() {
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

double Ms(std::int64_t ticks) {
    static const double hz = [] { LARGE_INTEGER value{}; QueryPerformanceFrequency(&value); return static_cast<double>(value.QuadPart); }();
    return static_cast<double>(ticks) * 1000 / hz;
}

// The caller of the function that `at` stands in. False where the stack cannot be followed.
bool Up(CONTEXT& at, bool first) {
    __try {
        DWORD64 base = 0, frame = 0;
        void* handler = nullptr;
        if (const auto entry = RtlLookupFunctionEntry(at.Rip, &base, nullptr)) {
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, at.Rip, entry, &at, &handler, &frame, nullptr);
            return true;
        }
        if (!first) return false;  // only the innermost function may have no entry
        at.Rip = *reinterpret_cast<const DWORD64*>(at.Rsp);
        at.Rsp += sizeof(DWORD64);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

class Watch final : public EndWatch {
public:
    explicit Watch(void (*say)(const char*)) : say_(say), stop_(CreateEventW(nullptr, TRUE, FALSE, nullptr)),
        timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {
        if (stop_) eyes_ = std::thread([this] { Run(); });
    }
    ~Watch() {
        if (stop_) SetEvent(stop_);
        if (eyes_.joinable()) eyes_.join();
        if (timer_) CloseHandle(timer_);
        if (stop_) CloseHandle(stop_);
    }

    void Begin() override {
        ULONG_PTR low = 0, high = 0;
        GetCurrentThreadStackLimits(&low, &high);
        top_.store(high, std::memory_order_relaxed);
        thread_.store(GetCurrentThreadId(), std::memory_order_relaxed);
        since_.store(Now(), std::memory_order_release);
    }
    void End() override {
        const auto took = Now() - since_.load(std::memory_order_relaxed);
        if (Ms(took) >= kLong) took_.store(took, std::memory_order_relaxed);
        since_.store(0, std::memory_order_release);
    }

private:
    // False when the watch ends.
    bool Sleep(double ms) const {
        LARGE_INTEGER due{.QuadPart = -static_cast<LONGLONG>(ms * 10'000)};
        const HANDLE both[]{stop_, timer_};
        if (timer_ && SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE))
            return WaitForMultipleObjects(2, both, FALSE, 1000) != WAIT_OBJECT_0;
        return WaitForSingleObject(stop_, static_cast<DWORD>(ms) + 1) != WAIT_OBJECT_0;
    }

    void Run() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);  // so that nothing comes between the hold and the release
        for (int lines = 0; lines < kLines;) {
            const auto since = since_.load(std::memory_order_acquire);
            const double lasted = since ? Ms(Now() - since) : 0;
            if (lasted < kLong) {
                if (!Sleep(std::clamp(kLong - lasted, 1., kIdle))) return;
                continue;
            }
            const bool looked = Look(since);
            const auto where = looked ? Names() : std::string("a place that could not be read");
            bool on = true;
            while (on && since_.load(std::memory_order_acquire) == since && Ms(Now() - since) < kGiveUp) on = Sleep(5);
            const bool over = since_.load(std::memory_order_acquire) != since;
            // One that ended before the look has nothing to tell.
            if (looked || !over) {
                ++lines;
                say_(std::format("end watch: xrEndFrame {} {:.0f} ms; after {:.0f} ms it waited in {} (held {:.0f} us to look){}",
                    over ? "took" : "still lasts after", Ms(over ? took_.load() : Now() - since), lasted, where, held_ * 1000,
                    lines == kLines ? "; no more lines in this session" : "").c_str());
            }
            while (on && since_.load(std::memory_order_acquire) == since) on = Sleep(kIdle);
            if (!on) return;
        }
    }

    // Holds the thread and copies its registers and the top of its stack. It may own any lock, the heap's and the loader's too, so
    // nothing here may take one before it goes on.
    bool Look(std::int64_t since) {
        const HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, thread_.load(std::memory_order_relaxed));
        if (!thread) return false;
        bool seen = false;
        at_ = {};
        at_.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
        const auto start = Now();
        if (SuspendThread(thread) != static_cast<DWORD>(-1)) {
            const auto top = top_.load(std::memory_order_relaxed);
            // Still the same frame: then the thread is this one, and it stands inside xrEndFrame.
            if (GetThreadContext(thread, &at_) && since_.load(std::memory_order_acquire) == since && at_.Rsp < top) {
                low_ = at_.Rsp & ~DWORD64{15};
                size_ = (std::min)(static_cast<std::size_t>(top - low_), stack_.size() * sizeof(M128A));
                __movsb(reinterpret_cast<unsigned char*>(stack_.data()), reinterpret_cast<const unsigned char*>(low_), size_);
                seen = true;
            }
            ResumeThread(thread);
        }
        held_ = Ms(Now() - start);
        CloseHandle(thread);
        return seen;
    }

    // Follows the copy from the innermost function out, and names each module where it changes.
    std::string Names() {
        const auto copy = reinterpret_cast<DWORD64>(stack_.data());
        const auto move = [&] {  // what points into the thread's stack has to point into the copy
            for (auto* value : {&at_.Rsp, &at_.Rbp, &at_.Rbx, &at_.Rsi, &at_.Rdi, &at_.R12, &at_.R13, &at_.R14, &at_.R15})
                if (*value >= low_ && *value < low_ + size_) *value += copy - low_;
        };
        std::string names;
        HMODULE last = nullptr;
        move();
        for (int depth = 0, named = 0; depth < kDepth && named < kNames; ++depth) {
            HMODULE module = nullptr;
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               reinterpret_cast<LPCWSTR>(at_.Rip), &module);
            if (!depth || module != last) {
                std::array<char, MAX_PATH> path{};
                std::string_view name = module && GetModuleFileNameA(module, path.data(), MAX_PATH) ? path.data() : "no module";
                name.remove_prefix(name.rfind('\\') + 1);
                names += std::format("{}{}+{:#x}", names.empty() ? "" : " < ", name, at_.Rip - reinterpret_cast<DWORD64>(module));
                last = module;
                ++named;
            }
            if (!Up(at_, !depth) || !at_.Rip) break;
            move();
            if (at_.Rsp < copy || at_.Rsp + sizeof(DWORD64) > copy + size_) break;
        }
        return names;
    }

    void (*say_)(const char*);
    HANDLE stop_, timer_;
    std::atomic<std::int64_t> since_{0}, took_{0};
    std::atomic<DWORD64> top_{0};
    std::atomic<DWORD> thread_{0};
    // The watch's own thread only.
    std::vector<M128A> stack_ = std::vector<M128A>(4096);  // 64 KB, aligned like a stack
    std::vector<CONTEXT> registers_ = std::vector<CONTEXT>(1);
    CONTEXT& at_ = registers_[0];
    DWORD64 low_ = 0;
    std::size_t size_ = 0;
    double held_ = 0;
    std::thread eyes_;  // the last one: it uses the others
};

Watch* g_watch = nullptr;  // not destroyed when the process ends: its thread is gone by then

}  // namespace

void StartEndWatch(void (*say)(const char*)) {
    wchar_t choice[8]{};
    const auto length = GetEnvironmentVariableW(L"DS2VR_END_WATCH", choice, 8);
    const bool on = length ? choice[0] == L'1' : GetEnvironmentVariableW(L"DS2VR_HEADSET", nullptr, 0) != 0;
    if (!on || g_watch) return;
    EndWatch::current = g_watch = new (std::nothrow) Watch(say);
    if (g_watch) say("end watch: on");
}

void StopEndWatch() {
    EndWatch::current = nullptr;
    delete std::exchange(g_watch, nullptr);
}

}  // namespace xr
