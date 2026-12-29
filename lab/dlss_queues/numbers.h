// The arithmetic of the bench, apart from the card: what a run of frames took, and whether two pictures are the same.
#pragma once

#include <cstdint>
#include <vector>

namespace queues {

double Median(std::vector<double> values);  // 0 for none

struct Picture {
    unsigned width = 0, height = 0;
    std::vector<std::uint32_t> pixels;  // R11G11B10_FLOAT
};

struct Difference {
    std::size_t pixels = 0;  // that differ at all; every one of them if the sizes do
    unsigned largest = 0;    // in steps of the format, over the three colours
};
Difference Compare(const Picture& one, const Picture& other);
std::size_t Colours(const Picture& picture);  // how many different values it holds: a blank one has one

// One round is A B B A, so a clock that drifts weighs on both alike. Each is the middle time of its frames.
struct Round {
    double a1, b1, b2, a2;
};
struct Saved {
    double a = 0, b = 0;              // us, the middle over the rounds
    double middle = 0, least = 0, most = 0;  // a - b
};
Saved Compare(const std::vector<Round>& rounds);

}  // namespace queues
