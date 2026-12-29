// When the game's memory on the card is worth a line in the log. In the simulator a card that was asked for more than it has took
// all slack from the pairs, and the card's own reading FELL then: only the budget and what went outside the card tell it.
#pragma once

#include <algorithm>
#include <cstdint>
#include <utility>

namespace core {

struct CardMemory {  // of this process, in MB
    std::uint64_t used = 0, budget = 0;             // on the card, and what Windows grants it there now
    std::uint64_t outside = 0, outside_budget = 0;  // in the PC's memory, reached over the bus
    std::int64_t demoted = -1;  // local allocations Windows has demoted, summed across priorities. -1 if not measured
};

struct MemoryNews {
    enum class Budget : std::uint8_t { Same, Over, Back } budget = Budget::Same;
    std::uint64_t grew = 0;  // MB more outside the card than at its least since the last news of that
    explicit operator bool() const { return budget != Budget::Same || grew; }
};

class MemoryState {
public:
    static constexpr std::uint64_t kGrowth = 256;
    static constexpr std::uint64_t kUnder = 64;  // under the budget by this much is back: at its very edge there would be a line a second

    MemoryNews See(const CardMemory& now) {
        MemoryNews news;
        if (!std::exchange(seen_, true)) least_ = now.outside;
        least_ = std::min(least_, now.outside);
        if (now.outside - least_ > kGrowth) {
            news.grew = now.outside - least_;
            least_ = now.outside;
        }
        const bool over = over_ ? now.used + kUnder > now.budget : now.budget && now.used > now.budget;
        if (over != over_) news.budget = over ? MemoryNews::Budget::Over : MemoryNews::Budget::Back;
        over_ = over;
        return news;
    }
    bool over() const { return over_; }

private:
    bool over_ = false, seen_ = false;
    std::uint64_t least_ = 0;
};

}  // namespace core
