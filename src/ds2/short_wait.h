#pragma once

#include <windows.h>
#include "ds2/qpc.h"

namespace ds2 {

// A wait of a millisecond that is one. Sleep(1) takes 15.5 ms unless the process has asked Windows for a finer clock, which
// Windows 11 no longer keeps for a program whose window is covered: a wait that long between two looks misses pairs.
class ShortWait {
public:
    ShortWait() : timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {}
    ~ShortWait() { if (timer_) CloseHandle(timer_); }
    ShortWait(const ShortWait&) = delete;
    ShortWait& operator=(const ShortWait&) = delete;
    // Optional pacing is skipped on systems without a high-resolution timer.
    bool Budget(double seconds) const { return seconds > 0 && seconds <= .029 && ParkTimer(seconds, 32); }

    // Shorten the kernel wait by at most 300 us. Finish only the unspent fraction.
    // Never spin for a missed deadline or turn a failed timer into a busy wait.
    template<class Now, class Park, class Pause>
    static bool Finish(double start, double delay, Now now, Park park, Pause pause) {
        // Four refreshes at a nominal 80 Hz can span just over 50 ms.
        if (!(start > 0 && delay > .0001 && delay <= .051)) return false;
        constexpr double tail = .0003;
        const double end = start + delay;
        if (delay > tail && !park(delay - tail)) return false;
        // QPC can stop advancing in a virtual machine. Bound the loop, including this case.
        for (unsigned i=0; i<30'000; ++i) {
            const double left = end - now();
            if (!(left > 0)) return true;
            if (left > tail + .000001) return false;
            pause();
        }
        return false;
    }

    bool Pair(double start, double delay) const {
        if (!timer_) return false;
        return Finish(start, delay, [] { return QpcSeconds(); }, [this](double s) { return s <= .029 ? Budget(s) : ParkTimer(s, 55); },
                      [] { YieldProcessor(); });
    }

    void Millisecond() const {
        LARGE_INTEGER due{.QuadPart = -10'000};  // in steps of 100 ns, from now
        if (timer_ && SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer_, 20);
        else Sleep(1);
    }

private:
    bool ParkTimer(double seconds, DWORD timeout_ms) const {
        if (!timer_) return false;
        LARGE_INTEGER due{.QuadPart = -static_cast<LONGLONG>(seconds * 1.0e7)};
        return SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE) && WaitForSingleObject(timer_, timeout_ms) == WAIT_OBJECT_0;
    }

    HANDLE timer_;
};

}  // namespace ds2
