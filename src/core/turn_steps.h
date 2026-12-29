// How evenly a stick turn was shown: the angle from each picture that the headset got to the next, as one line for the log once the turn
// is over, and sums for the status. A picture that stayed for more refreshes than the others is a stop of the world: "4x250" is 2.5
// degrees after four of them.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>

#include "core/even_turn.h"

namespace core {

class TurnSteps {
public:
    struct Sums {
        std::uint64_t pictures = 0, stood = 0, uneven = 0;      // shown in turns, and of them: nearly no step, and more than a quarter off
        std::uint64_t drawn_stood = 0, drawn_uneven = 0;        // the same without the turn that they were given
        std::uint64_t turned = 0;                               // thousandths of a degree that they were turned by, without the sign
        std::array<std::uint64_t, 6> cycles{};                  // pictures that came one, two, ... six or more refreshes after the last
    };

    // Each picture as it goes to the headset, seen at `seen`, where a refresh takes `refresh` nanoseconds. Gives a line when a turn has just ended.
    std::string Shown(std::int64_t seen, std::int64_t refresh, const EvenTurn::Look& look) {
        const auto passed = seen - seen_;
        const bool follows = seen_ > 0 && refresh > 0 && passed > 0 && passed < kPause;
        const auto step = [](float to, float from) { return std::remainder(to - from, 360.f); };
        const float even = step(look.even, last_.even), drawn = step(look.drawn, last_.drawn), shown = step(look.shown(), last_.shown());
        seen_ = seen;
        last_ = look;
        const bool turns = follows && std::abs(even) > kTurns * static_cast<float>(passed) * 1e-9f;
        std::string line;
        if (!turns) {
            still_ += follows ? passed : kEnd;
            if (still_ >= kEnd) line = End();
            return line;
        }
        still_ = 0;
        const float way = even < 0 ? -1.f : 1.f, least = std::abs(even) * .1f, off = std::abs(even) * .25f;
        ++now_.pictures, now_.stood += shown * way < least, now_.uneven += std::abs(shown - even) > off;
        now_.drawn_stood += drawn * way < least, now_.drawn_uneven += std::abs(drawn - even) > off;
        now_.turned += static_cast<std::uint64_t>(std::abs(look.turn) * 1000);
        const auto refreshes = std::lround(static_cast<double>(passed) / static_cast<double>(refresh));
        ++now_.cycles[static_cast<std::size_t>(std::clamp(refreshes, 1l, 6l) - 1)];
        angle_ += even;
        length_ += passed;
        if (count_ < steps_.size()) {
            const auto hundredths = [&](float value) { return static_cast<std::int16_t>(std::lround(std::clamp(value * way, -99.f, 99.f) * 100)); };
            steps_[count_] = {static_cast<std::int16_t>(refreshes), hundredths(drawn), hundredths(shown)};
        }
        ++count_;
        return line;
    }

    const Sums& sums() const { return sums_; }

private:
    struct Step {
        std::int16_t refreshes, drawn, shown;  // hundredths of a degree, the way of the turn
    };
    static constexpr std::int64_t kPause = 200'000'000, kEnd = 150'000'000;  // a pause in the pictures, and in the turn
    static constexpr float kTurns = 5;           // degrees/s
    static constexpr std::size_t kFewest = 20;  // pictures: a shorter turn tells nothing

    std::string End() {
        const auto now = std::exchange(now_, {});
        const auto count = std::exchange(count_, 0);
        const auto angle = std::exchange(angle_, 0.f);
        const auto length = std::exchange(length_, 0);
        still_ = 0;
        sums_.pictures += now.pictures, sums_.stood += now.stood, sums_.uneven += now.uneven;
        sums_.drawn_stood += now.drawn_stood, sums_.drawn_uneven += now.drawn_uneven, sums_.turned += now.turned;
        for (std::size_t i = 0; i < now.cycles.size(); ++i) sums_.cycles[i] += now.cycles[i];
        if (count < kFewest) return {};
        char head[200];
        std::snprintf(head, sizeof head, "stick turn: %.0f degrees in %.2f s, %zu pictures; shown: %llu stood, %llu uneven; as drawn: %llu, %llu; refreshes for each:",
                      angle, static_cast<double>(length) * 1e-9, count,
                      static_cast<unsigned long long>(now.stood), static_cast<unsigned long long>(now.uneven),
                      static_cast<unsigned long long>(now.drawn_stood), static_cast<unsigned long long>(now.drawn_uneven));
        std::string line = head;
        for (std::size_t i = 0; i < now.cycles.size(); ++i) {
            if (now.cycles[i]) line += " " + std::to_string(i + 1) + "x:" + std::to_string(now.cycles[i]);
        }
        line += "; steps in hundredths of a degree, as drawn/as shown:";
        for (std::size_t i = 0; i < std::min(count, steps_.size()); ++i) {
            const auto& step = steps_[i];
            line += ' ';
            if (step.refreshes != 1) line += std::to_string(step.refreshes) + "x";
            line += std::to_string(step.drawn);
            if (step.shown != step.drawn) line += "/" + std::to_string(step.shown);
        }
        if (count > steps_.size()) line += " ...";
        return line;
    }

    Sums sums_, now_;
    std::array<Step, 270> steps_{};  // three seconds of 90 Hz
    std::size_t count_ = 0;
    float angle_ = 0;
    EvenTurn::Look last_;
    std::int64_t seen_ = 0, still_ = 0, length_ = 0;
};

}  // namespace core
