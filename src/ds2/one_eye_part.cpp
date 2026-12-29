#include "ds2/one_eye_part.h"

#include <algorithm>
#include <cmath>

namespace ds2 {

using namespace decima::dlss;

std::optional<Tile> OwnPart(Size eye, const std::array<float, 4>& whole, const std::array<float, 4>& own, Size made) {
    struct Line { std::int32_t from, length; };
    // `low` and `high`: where the eye's own part begins and ends, as shares of the whole.
    const auto along = [](std::int32_t size, float low, float high, std::int32_t to) -> std::optional<Line> {
        const std::int32_t least = (to + 15) / 16 * 8;
        if (least > size || !(low < high)) return {};
        const auto length = static_cast<float>(size);
        const auto first = std::clamp(static_cast<std::int32_t>(std::lround(low * length)), 0, size);
        const auto last = std::clamp(static_cast<std::int32_t>(std::lround(high * length)), first, size);
        const auto wide = std::max(last - first, least);
        const auto from = std::clamp(first - (wide - (last - first)) / 2, 0, size - wide);
        return Line{std::min(from, first), wide};
    };
    const float across = whole[1] - whole[0], down = whole[3] - whole[2];
    const auto x = along(eye.width, (own[0] - whole[0]) / across, (own[1] - whole[0]) / across, made.width);
    const auto y = along(eye.height, (whole[3] - own[3]) / down, (whole[3] - own[2]) / down, made.height);
    if (!x || !y) return {};
    return Tile{x->from, 0, {x->length, y->length}, made, y->from};
}

std::array<float, 4> ShareOf(const Tile& part, Size eye) {
    const auto wide = static_cast<float>(eye.width), high = static_cast<float>(eye.height);
    return {static_cast<float>(part.drawn_left) / wide, static_cast<float>(part.drawn_top) / high, static_cast<float>(part.drawn.width) / wide, static_cast<float>(part.drawn.height) / high};
}

bool TurnHistory::Same(const std::optional<Part>& a, const Part& b) {
    if (!a || a->first != b.first) return false;
    // Its ends lie on whole pixels, so each size that is drawn moves them a little: by less than two pixels of what DLSS makes. That is no other place.
    const auto off = [&](std::size_t i, bool end) {
        const auto at = [&](const std::array<float, 4>& part) { return part[i] + (end ? part[i + 2] : 0); };
        return std::abs(at(a->second) - at(b.second)) * static_cast<float>(i ? b.first.made.height : b.first.made.width) > 2;
    };
    return !off(0, false) && !off(1, false) && !off(0, true) && !off(1, true);
}

std::optional<std::array<float, 4>> TurnHistory::Before(std::size_t side, const Part& part) const {
    const auto& eye = eyes_[side];
    if (!eye.before || !eye.made || eye.before->first != part.first || !Same(eye.made, *eye.before)) return {};
    return eye.made->second;
}

render::PartMove MoveOf(const std::array<float, 4>& now, const std::array<float, 4>& before, Size part, const std::array<float, 2>& unit) {
    render::PartMove out;
    const std::array size{static_cast<float>(part.width), static_cast<float>(part.height)};
    for (std::size_t i = 0; i < 2; ++i) {
        // A pixel at the share p of this part lies at now + p * wide of the eye, and was at (that + its own way - before) / had of the other part.
        const float wide = now[i + 2], had = before[i + 2];
        out.times[i] = wide / had;
        out.from[i] = unit[i] * size[i] * (now[i] - before[i]) / had;
        out.across[i] = unit[i] * (wide / had - 1);
    }
    return out;
}

bool TurnHistory::Follows(std::size_t side, const Part& part) {
    auto& eye = eyes_[side];
    eye.told = part;
    return Same(eye.before, part) && Same(eye.made, part);
}

}  // namespace ds2
