// Which threads of the game work, for a trial that asks. On 22 December 2026 a pair took 35 ms while the thread that takes
// the camera worked for 22 of them and the card was not full: something else held the game up, and no record told what.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>

namespace ds2 {

class ThreadTimes {
public:
    // Where the times come from: Windows, or a test.
    struct Clocks {
        std::int64_t (*ticks)();                           // of QpcTicks
        std::uint64_t (*clock)();                          // the processor's constant clock
        bool (*cycles)(void* thread, std::uint64_t& had);  // how much of it a thread had
    };
    ThreadTimes();
    explicit ThreadTimes(const Clocks& clocks) : clocks_(clocks) {}
    ~ThreadTimes();
    ThreadTimes(const ThreadTimes&) = delete;
    ThreadTimes& operator=(const ThreadTimes&) = delete;

    // The busiest threads of this process between the last two readings, as [id, name, percent of one core], and the cores that all of
    // them kept busy. It reads at most once in `apart` milliseconds, on the thread that asks, and stops none. The first reading lists
    // the threads of the computer, which has taken 60 ms: hold no lock, and ask once before what is to be measured.
    std::string Json(std::uint64_t apart = 1900);

private:
    struct Thread {
        void* handle = nullptr;
        std::uint64_t cycles = 0;
        std::string name;
    };
    void Look();

    const Clocks clocks_;
    std::mutex lock_;
    std::map<unsigned, Thread> threads_;
    std::int64_t at_ = 0;
    std::uint64_t clock_ = 0;
    bool looked_ = false;
    std::string text_ = "null";
};

// `threads`, a command for trials. Nothing else asks: in `vr status`, which holds a lock that the headset's thread needs in every
// frame, the list made that thread miss a pair of the game every ten seconds (23 December 2026).
bool ThreadsCommand(const char* request, char* answer, std::size_t size);

}  // namespace ds2
