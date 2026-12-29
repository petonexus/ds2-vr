// Where a pair's time goes, for the log of a headset session. On 22 December 2026 a third of one ran at 27 pairs a second with no
// slack and a card that was not full, and nothing in the log told whether the game's thread worked, waited or stood on a slow core.
#pragma once

#include <d3d12.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

#include "ds2/qpc.h"

namespace ds2 {

// What the clocks say about the thread that asks, at one moment. A test gives its own.
struct ThreadStamp {
    std::int64_t at = 0;                  // ticks of QpcTicks
    std::uint64_t clock = 0, cycles = 0;  // the processor's constant clock, and how much of it this thread had
    unsigned thread = 0, processor = 0;   // no thread: Windows did not tell
    static ThreadStamp Now();
    std::optional<std::uint64_t> CpuMicrosSince(const ThreadStamp& before) const;
};

class PairLoad {
public:
    // The thread that takes the camera, once for each pair, before it waits for a head.
    void Camera(const ThreadStamp& now = ThreadStamp::Now());
    // The presenting thread: so many earlier pictures are still with the card. With the queue the next camera also tells whether the
    // card still worked on this one. A game that waits for the card finds it done nearly always, and one that does not, busy.
    // `drawn` and `present`: when its camera was taken and when it was shown, in ticks of QpcTicks.
    void Shown(unsigned behind, ID3D12CommandQueue* queue = nullptr, std::int64_t drawn = 0, std::int64_t present = 0,
               std::int64_t now = QpcTicks());
    // The headset's thread: the card is done with that pair, and the headset shows it first at `display` (nanoseconds).
    void Finished(std::int64_t drawn, std::int64_t now = QpcTicks());
    // Returns this pair's number for the hitch record, zero if unknown. The previous display may have skipped
    // one or more pictures. A menu or broken clock starts a new stretch (previous = 0).
    std::uint64_t Seen(std::int64_t present, std::int64_t display, std::int64_t previous);
    struct Newest {
        std::uint64_t number = 0;  // as `last_pair` below
        double since = 0;          // seconds from the camera of the pair before to its own. 0: not two yet
    };
    Newest Last() const;
    std::string Json(bool clocks = false) const;  // sums, last pairs, and their camera stamps only for a GPU sample
    unsigned camera_thread() const { return thread_; }
    unsigned showing_thread() const { return showing_; }

private:
    struct Pair {
        std::int64_t drawn = 0, present = 0, finished = 0;  // ticks
        std::int64_t seen = 0;                              // nanoseconds, on the headset's clock
        std::uint64_t previous = 0;  // number of the last pair shown before this one, if adjacent on the display clock
    };
    static constexpr std::size_t kPairs = 96;  // three seconds: the log of a headset session asks more often
    mutable std::mutex lock_;                  // of the two below, held for no longer than a copy
    std::array<Pair, kPairs> last_{};
    std::uint64_t count_ = 0;
    std::uint64_t seen_number_ = 0;
    std::int64_t seen_present_ = 0;

    std::atomic<std::uint64_t> pairs_ = 0, cpu_us_ = 0, slow_ = 0, moved_ = 0, rest_us_ = 0, asked_ = 0, busy_ = 0;
    std::array<std::atomic<std::uint64_t>, 4> behind_{};
    std::atomic<std::int64_t> shown_at_ = 0;
    std::uint64_t cycles_ = 0, clock_ = 0;  // the camera's thread alone
    std::int64_t at_ = 0;
    std::atomic<unsigned> thread_ = 0, showing_ = 0;
    ID3D12CommandQueue* queue_ = nullptr;  // the presenting thread's: the first one it sees
    std::atomic<ID3D12Fence*> fence_ = nullptr;  // kept to the end of the process: the card may still have to reach it
    std::atomic<std::uint64_t> question_ = 0;
    std::uint64_t answered_ = 0;  // the camera's thread
};

// Whether this logical processor is one of the slower kind of a processor that has two.
bool SlowCore(unsigned processor);

PairLoad& GamePairLoad();

}  // namespace ds2
