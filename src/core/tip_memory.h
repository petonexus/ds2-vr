// What his hands have learned of the tutorial's tips (core/tips.h): how often each gesture worked, and on what day last. His fit.json
// keeps it, by the names of the tips, so a new one may stand anywhere among the others.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace core {

struct JsonValue;

unsigned Today();  // days since 1970

struct TipMemory {
    static constexpr std::size_t kRoom = 32;                  // tips: one bit of a word for each
    static constexpr unsigned kLearned = 3, kForgotten = 14;  // times that it worked, and days without it after which its tip comes back
    struct Use {
        std::uint8_t times = 0;
        std::uint16_t day = 0;  // since 1970
        bool operator==(const Use&) const = default;
    };
    std::array<Use, kRoom> uses{};

    bool Knows(std::size_t tip, unsigned day) const {
        const auto& use = uses[tip];
        return use.times >= kLearned && day <= use.day + kForgotten;  // a clock that was set back forgets nothing
    }
    // These worked once more. True when there is something new to keep.
    bool Note(std::uint32_t worked, unsigned day) {
        const auto before = uses;
        for (std::size_t i = 0; i < kRoom; ++i)
            if (worked >> i & 1) uses[i] = {static_cast<std::uint8_t>(uses[i].times < kLearned ? uses[i].times + 1u : kLearned), static_cast<std::uint16_t>(day)};
        return uses != before;
    }
    unsigned Tried() const {  // how many of them ever worked
        unsigned count = 0;
        for (const auto& use : uses) count += use.times > 0;
        return count;
    }
    // {"Gun RightGrip": [3, 20813], ...}: the times and the day of each that ever worked.
    std::string Json() const;
    static TipMemory FromJson(const JsonValue& kept);  // what is no tip of this build, or no number, is left out

    bool operator==(const TipMemory&) const = default;
};

}  // namespace core
