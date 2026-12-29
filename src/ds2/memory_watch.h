// The game's own card memory once a second, on a thread that no frame waits for: for `vr status`, and a line in the log when it
// passes what Windows grants it, comes back, or goes outside the card. And whether other programs keep the card busy in its place (ds2/card_crowd.h).
#pragma once

#include <windows.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "core/memory_state.h"
#include "ds2/card_crowd.h"
#include "ds2/card_programs.h"

namespace ds2 {

class MemoryWatch {
public:
    using Read = std::function<std::optional<core::CardMemory>()>;

    ~MemoryWatch() { Stop(); }
    using Parts = std::function<std::optional<CardParts>()>;  // since the last call
    using Programs = std::function<std::string()>;  // which programs have memory on the card, for the log
    // `pace` is the pairs a second, for the line. The others are called on the watch's own thread. `programs` once in the first quiet pair,
    // as something to compare with, and then while other programs keep the card busy, and after it.
    void Start(Read read, std::function<void(const std::string& line)> say, std::function<std::uint64_t()> pace,
               std::chrono::milliseconds each = std::chrono::seconds(1), Parts parts = {}, Programs programs = {});
    void Stop();  // waits for a reading that is under way, not for the next one
    std::string Json(std::uint64_t now_ms) const;
    std::optional<std::int64_t> Free(std::uint64_t* read_at = nullptr) const;  // MB still granted, and when the reading began
    bool Crowded() const { return crowded_; }  // other programs keep the card busy

private:
    void Run(std::stop_token stop, const Read& read, const std::function<void(const std::string& line)>& say,
             const std::function<std::uint64_t()>& pace, std::chrono::milliseconds each, const Parts& parts, const Programs& programs);
    void SeeParts(const Parts& parts, const Programs& programs, std::uint64_t pace, const std::function<void(const std::string& line)>& say);

    std::atomic<core::CardMemory> last_{core::CardMemory{}};
    std::atomic<std::uint64_t> samples_ = 0, samples_over_ = 0, at_ = 0;
    std::atomic<bool> over_ = false, crowded_ = false;
    std::atomic<std::uint64_t> crowds_ = 0, crowded_looks_ = 0;
    std::atomic<float> game_part_ = -1, others_part_ = -1, paging_part_ = -1;  // below 0: not known
    CrowdRule crowd_;  // of the watch's thread, as the next two
    bool compared_ = false;           // the programs were told in a quiet pair
    std::uint64_t long_crowded_ = 0;  // looks
    std::jthread thread_;
};

// Of this process on the card with this name, from DXGI. The way there is looked up at the first reading.
MemoryWatch::Read CardMemoryReader(LUID card, bool include_demotions = false);

}  // namespace ds2
