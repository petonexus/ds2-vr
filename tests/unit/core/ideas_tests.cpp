// Each idea has a number of its own, and turning one off leaves the others as they are.
#include "core/ideas.h"

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

namespace {

void Check(bool ok, const char* why) {
    if (ok) return;
    std::fprintf(stderr, "ideas: %s\n", why);
    std::exit(1);
}

}  // namespace

int main() {
    using core::Idea;
    using core::Ideas;
    constexpr auto kCount = static_cast<std::size_t>(Idea::Count);
    for (std::size_t i = 0; i < kCount; ++i) Check(Ideas::On(static_cast<Idea>(i)), "without a host all are on");

    static std::map<std::string, std::atomic<double>> numbers;
    Ideas::Hear([&](const char* name, double starts) {
        auto& number = numbers[name];
        number = starts;
        return &number;
    });
    Check(numbers.size() == kCount, "each has a name of its own");
    for (std::size_t i = 0; i < kCount; ++i)
        Check(Ideas::On(static_cast<Idea>(i)) == (core::kIdeas[i].starts > 0), "and starts as its row says");
    for (auto& [name, number] : numbers) number = 1;
    for (std::size_t off = 0; off < kCount; ++off) {
        numbers[core::kIdeas[off].name] = 0;
        for (std::size_t i = 0; i < kCount; ++i) Check(Ideas::On(static_cast<Idea>(i)) == (i != off), "one that is off takes no other with it");
        numbers[core::kIdeas[off].name] = 1;
    }
    Ideas::Turn(Idea::Map, false);
    Check(!Ideas::On(Idea::Map) && Ideas::On(Idea::Ladder), "the menu turns one off as well");
    numbers["idea.map"] = 0;
    Check(!Ideas::On(Idea::Map), "a trial's number after it");
    numbers["idea.map"] = 1;
    Check(Ideas::On(Idea::Map), "and whoever spoke last counts");
    std::puts("each idea is turned off by itself");
}
