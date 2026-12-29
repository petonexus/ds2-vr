// Which threads work: one that does and one that sleeps must read differently, each under its own name.
#include "ds2/thread_times.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <semaphore>
#include <string>
#include <thread>

#include "ds2/qpc.h"

namespace {

void Check(bool ok, const std::string& why) {
    if (ok) return;
    std::fprintf(stderr, "thread times: %s\n", why.c_str());
    std::exit(1);
}

double PercentOf(const std::string& report, const std::string& name) {
    const auto at = report.find("\"" + name + "\",");
    return at == std::string::npos ? -1 : std::atof(report.c_str() + at + name.size() + 3);
}

// The clocks of the test. The threads are real, and how much the processor gave them is not: a busy PC must change nothing.
std::int64_t g_ms = 0;
unsigned g_works = 0;
constexpr std::uint64_t kClock = 3'000'000;  // of the processor's constant clock in a millisecond

const ds2::ThreadTimes::Clocks kClocks{
    [] { return ds2::QpcFrequency() + g_ms * ds2::QpcFrequency() / 1000; },
    [] { return kClock + static_cast<std::uint64_t>(g_ms) * kClock; },
    [](void* thread, std::uint64_t& had) {
        had = GetThreadId(thread) == g_works ? static_cast<std::uint64_t>(g_ms) * kClock * 3 / 4 : 5;
        return true;
    },
};

}  // namespace

int main() {
    std::atomic<bool> named = false;
    std::counting_semaphore<2> end{0};
    std::binary_semaphore stop{0};
    std::jthread works([&] {
        SetThreadDescription(GetCurrentThread(), L"works");
        g_works = GetCurrentThreadId();
        named = true, named.notify_all();
        end.acquire();
    });
    named.wait(false), named = false;
    std::jthread sleeps([&] {
        SetThreadDescription(GetCurrentThread(), L"sleeps");
        named = true, named.notify_all();
        stop.acquire();
    });
    named.wait(false);

    ds2::ThreadTimes times(kClocks);
    Check(times.Json(100) == "null", "the first reading only begins");
    g_ms = 400;
    const auto report = times.Json(100);
    Check(PercentOf(report, "works") == 75, "one thread has three quarters of a core: " + report);
    Check(PercentOf(report, "sleeps") == 0, "the other sleeps: " + report);
    g_ms = 450;
    Check(times.Json(100) == report, "asked again too early it gives the same answer");
    // Listing the threads again would hold up the game: later ones stay unknown, however long it runs.
    named = false;
    std::jthread later([&] {
        SetThreadDescription(GetCurrentThread(), L"later");
        named = true, named.notify_all();
        end.acquire();
    });
    named.wait(false);
    for (g_ms = 20'000; g_ms <= 60'000; g_ms += 20'000)
        Check(PercentOf(times.Json(100), "later") == -1 && PercentOf(times.Json(100), "works") >= 0, "the threads are listed once: " + times.Json(100));
    end.release(2);
    stop.release();

    // The clocks of Windows: a thread that runs has had some of the processor's time, however little.
    ds2::ThreadTimes real;
    Check(real.Json(0) == "null", "the first reading of Windows' clocks only begins");
    Check(real.Json(0).find("\"busiest\": [[") != std::string::npos, "and the second tells of threads");
    std::printf("thread times: all passed\n  %s\n", report.c_str());
    return 0;
}
