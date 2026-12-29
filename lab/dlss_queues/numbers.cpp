#include "numbers.h"

#include <algorithm>
#include <unordered_set>

namespace queues {

double Median(std::vector<double> values) {
    if (values.empty()) return 0;
    std::sort(values.begin(), values.end());
    const std::size_t half = values.size() / 2;
    return values.size() % 2 ? values[half] : (values[half - 1] + values[half]) / 2;
}

Difference Compare(const Picture& one, const Picture& other) {
    if (one.width != other.width || one.height != other.height || one.pixels.size() != other.pixels.size())
        return {std::max(one.pixels.size(), other.pixels.size()), ~0u};
    Difference difference;
    for (std::size_t i = 0; i < one.pixels.size(); ++i) {
        const std::uint32_t a = one.pixels[i], b = other.pixels[i];
        if (a == b) continue;
        ++difference.pixels;
        const auto step = [&](unsigned shift, unsigned mask) {
            const unsigned x = (a >> shift) & mask, y = (b >> shift) & mask;
            difference.largest = std::max(difference.largest, x > y ? x - y : y - x);
        };
        step(0, 0x7ff);
        step(11, 0x7ff);
        step(22, 0x3ff);
    }
    return difference;
}

std::size_t Colours(const Picture& picture) {
    return std::unordered_set<std::uint32_t>(picture.pixels.begin(), picture.pixels.end()).size();
}

Saved Compare(const std::vector<Round>& rounds) {
    if (rounds.empty()) return {};
    std::vector<double> a, b, saved;
    for (const Round& round : rounds) {
        a.push_back((round.a1 + round.a2) / 2);
        b.push_back((round.b1 + round.b2) / 2);
        saved.push_back(a.back() - b.back());
    }
    const auto [least, most] = std::minmax_element(saved.begin(), saved.end());
    return {Median(a), Median(b), Median(saved), *least, *most};
}

}  // namespace queues
