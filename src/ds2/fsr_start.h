// Measure the game's own common FSR calls before the first draw with stereo inputs.
// Render thread only. An absent draw ID does not say which camera the game used.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

#include "ds2/qpc.h"

namespace ds2 {

class FsrStart {
public:
    // A first attempt can return the profile before the game has supplied any inputs.
    // Stop after a few attempts or as soon as we see inputs. No sampling during play.
    static constexpr unsigned kAttempts = 4;

    void Begin(std::int64_t now = QpcTicks()) noexcept {
        if (now <= 0 || start_ || attempts_ == kAttempts) return;
        ++attempts_;
        start_ = now;
        calls_ = 0;
        first_ = longest_ = total_ = waiting_ = 0;
    }

    template<class Call, class Clock = decltype(&QpcTicks)>
    void Original(Call call, Clock clock = QpcTicks) {
        if (!start_) return call();
        const auto before = clock();
        call();
        const auto after = clock();
        if (before < start_ || after < before) {
            start_ = 0;
            return;
        }
        const auto took = after - before;
        if (calls_++ == 0) {
            waiting_ = before - start_;
            first_ = took;
        }
        total_ += took;
        longest_ = std::max(longest_, took);
    }

    // CPU wall time only. The first draw with inputs may still fail or use the common dispatch.
    void End(bool inputs, auto log) {
        if (!start_) return;
        const auto line = Take(inputs, QpcTicks(), QpcFrequency());
        if (!line.empty()) log(line.c_str());
    }

    std::string Take(bool inputs, std::int64_t now, std::int64_t frequency) {
        if (!start_) return {};
        const auto start = start_;
        start_ = 0;
        if (inputs) attempts_ = kAttempts;
        if (now < start || frequency <= 0) return {};
        const auto us = [frequency](std::int64_t ticks) {
            return std::to_string(static_cast<std::uint64_t>(static_cast<double>(ticks) * 1e6 / static_cast<double>(frequency)));
        };
        std::string line = std::string("FSR startup: end=") + (inputs ? "draw inputs" : "profile return") +
                           ", span_us=" + us(now - start) + ", original_calls=" + std::to_string(calls_);
        if (calls_) line += ", before_first_us=" + us(waiting_) + ", first_us=" + us(first_) +
                            ", longest_us=" + us(longest_) + ", total_us=" + us(total_);
        return line;
    }

private:
    unsigned attempts_ = 0, calls_ = 0;
    std::int64_t start_ = 0, first_ = 0, longest_ = 0, total_ = 0, waiting_ = 0;
};

}  // namespace ds2
