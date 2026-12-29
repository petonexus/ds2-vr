#include "blocks.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>

namespace judge {
namespace {

constexpr int kBlock = 8;          // side of a patch on the small copy
constexpr double kReach = 0.22;    // how far sideways to look, as a fraction of the width, either way
constexpr double kBeyond = 0.45;   // and how far nearer still, for a patch that found no twin within that reach
constexpr double kLift = 0.03;     // how far up and down to look, as a fraction of the width
constexpr double kMinDetail = 4.0; // a patch flatter than this (standard deviation, in levels) has nothing to find
constexpr double kMinFlat = 1.5;   // nor does a place that flat
constexpr double kMinScore = 0.8;
constexpr double kDistinct = 0.1;  // how far the best place must beat every other place
constexpr int kAgree = 1;          // how far the way back may land from where it started, on the small copy
constexpr int kRefine = 2;         // how far each finer picture looks around the answer of the coarser one

struct Sums {
    std::int64_t sum = 0, square = 0;
};

Sums Direct(const Gray& gray, int x, int y, int n) {
    Sums out;
    for (int i = 0; i < n; ++i) {
        const std::uint8_t* row = gray.row(y + i) + x;
        for (int j = 0; j < n; ++j) {
            out.sum += row[j];
            out.square += row[j] * row[j];
        }
    }
    return out;
}

// The sums of any square of a picture in four reads.
class Integral {
public:
    explicit Integral(const Gray& gray) : stride_(gray.width + 1) {
        sum_.assign(static_cast<std::size_t>(stride_) * (gray.height + 1), 0);
        square_ = sum_;
        for (int y = 0; y < gray.height; ++y) {
            std::uint64_t row = 0, row_square = 0;
            for (int x = 0; x < gray.width; ++x) {
                const std::uint64_t value = gray.row(y)[x];
                row += value;
                row_square += value * value;
                const std::size_t at = Index(x + 1, y + 1);
                sum_[at] = sum_[at - stride_] + row;
                square_[at] = square_[at - stride_] + row_square;
            }
        }
    }

    Sums Window(int x, int y, int n) const {
        const auto of = [&](const std::vector<std::uint64_t>& table) {
            return static_cast<std::int64_t>(table[Index(x + n, y + n)] + table[Index(x, y)] - table[Index(x + n, y)] -
                                             table[Index(x, y + n)]);
        };
        return {of(sum_), of(square_)};
    }

private:
    std::size_t Index(int x, int y) const { return static_cast<std::size_t>(y) * stride_ + x; }

    int stride_;
    std::vector<std::uint64_t> sum_, square_;
};

std::int64_t Dot(const Gray& a, int ax, int ay, const Gray& b, int bx, int by, int n) {
    std::int64_t total = 0;
    for (int i = 0; i < n; ++i) {
        const std::uint8_t* p = a.row(ay + i) + ax;
        const std::uint8_t* q = b.row(by + i) + bx;
        std::int32_t row = 0;
        for (int j = 0; j < n; ++j) row += p[j] * q[j];
        total += row;
    }
    return total;
}

// Zero-mean normalised correlation of two squares of n x n pixels from their sums. -1 when the second is too flat.
double Correlation(std::int64_t dot, const Sums& a, const Sums& b, std::int64_t n) {
    const std::int64_t count = n * n;
    const double covariance = static_cast<double>(count * dot - a.sum * b.sum);
    const double spread_a = static_cast<double>(count * a.square - a.sum * a.sum);
    const double spread_b = static_cast<double>(count * b.square - b.sum * b.sum);
    if (spread_a <= 0 || spread_b < kMinFlat * kMinFlat * static_cast<double>(count * count)) return -1;
    return covariance / std::sqrt(spread_a * spread_b);
}

bool Detailed(const Sums& a, int n) {
    const double count = static_cast<double>(n) * n;
    return static_cast<double>(a.square) * count - static_cast<double>(a.sum) * static_cast<double>(a.sum) >=
           kMinDetail * kMinDetail * count * count;
}

struct Peak {
    int dx = 0, dy = 0;
    double score = -2, rival = -2;  // the best score, and the best of the places that are not it
    bool at_edge = false;           // the best place was the last one looked at: the real one may lie beyond

    bool Sure() const { return !at_edge && score >= kMinScore && score - rival >= kDistinct; }
};

// All the places a patch could be, for a sideways offset of dx and an upward one of dy that the destination holds at
// (x + sign * dx, y + sign * dy). A patch of the left picture sits to the right of its twin: sign is -1 going there
// and +1 coming back. Offsets below `nearer_than` are not looked at.
Peak Search(const Gray& from, const Gray& to, const Integral& to_sums, int x, int y, int sign, int reach, int lift,
            std::vector<float>& grid, int nearer_than = INT_MIN) {
    const Sums a = Direct(from, x, y, kBlock);
    const auto range = [&](int at, int extent, int radius) {
        return sign < 0 ? std::pair{std::max(-radius, at - (extent - kBlock)), std::min(radius, at)}
                        : std::pair{std::max(-radius, -at), std::min(radius, extent - kBlock - at)};
    };
    auto [low_x, high_x] = range(x, to.width, reach);
    low_x = std::max(low_x, nearer_than);
    const auto [low_y, high_y] = range(y, to.height, lift);
    const int columns = 2 * reach + 1;
    grid.assign(static_cast<std::size_t>(columns) * (2 * lift + 1), -2.0f);
    Peak best;
    for (int dy = low_y; dy <= high_y; ++dy) {
        for (int dx = low_x; dx <= high_x; ++dx) {
            const int bx = x + sign * dx, by = y + sign * dy;
            const double score = Correlation(Dot(from, x, y, to, bx, by, kBlock), a, to_sums.Window(bx, by, kBlock), kBlock);
            grid[static_cast<std::size_t>(dy + lift) * columns + dx + reach] = static_cast<float>(score);
            if (score > best.score) best = {dx, dy, score, -2};
        }
    }
    best.at_edge = best.dx == low_x || best.dx == high_x || best.dy == low_y || best.dy == high_y;
    // A rival is another top of the score, not the slope of this one: soft pictures have wide tops.
    const auto score_at = [&](int dx, int dy) {
        return dx < low_x || dx > high_x || dy < low_y || dy > high_y
                   ? -2.0f
                   : grid[static_cast<std::size_t>(dy + lift) * columns + dx + reach];
    };
    for (int dy = low_y; dy <= high_y; ++dy) {
        for (int dx = low_x; dx <= high_x; ++dx) {
            const float here = score_at(dx, dy);
            if (here <= best.score - kDistinct || (std::abs(dx - best.dx) <= 1 && std::abs(dy - best.dy) <= 1)) continue;
            bool top = true;
            for (int ny = -1; ny <= 1 && top; ++ny) {
                for (int nx = -1; nx <= 1; ++nx) top = top && score_at(dx + nx, dy + ny) <= here;
            }
            if (top) best.rival = std::max<double>(best.rival, here);
        }
    }
    return best;
}

// One patch of the left picture and the right picture it is compared with, at one size.
class Patch {
public:
    Patch(const Gray& left, const Gray& right, int x, int y, int n)
        : left_(left), right_(right), x_(x), y_(y), n_(n), sums_(Direct(left, x, y, n)) {}

    // -2 where the right picture has no such place.
    double Score(int dx, int dy) const {
        const int bx = x_ - dx, by = y_ - dy;
        if (bx < 0 || by < 0 || bx + n_ > right_.width || by + n_ > right_.height) return -2;
        return Correlation(Dot(left_, x_, y_, right_, bx, by, n_), sums_, Direct(right_, bx, by, n_), n_);
    }

private:
    const Gray &left_, &right_;
    int x_, y_, n_;
    Sums sums_;
};

// The top of the parabola through three scores, as an offset from the middle one.
double Vertex(double before, double at, double after) {
    const double bend = before - 2 * at + after;
    if (bend >= 0 || before < -1 || after < -1) return 0;
    return std::clamp(0.5 * (before - after) / bend, -0.5, 0.5);
}

// Takes an answer found on the smallest picture down to the pictures themselves, one halving at a time.
bool Refine(const std::vector<Gray>& left, const std::vector<Gray>& right, int x, int y, Peak found, Match& out) {
    const int top = static_cast<int>(left.size()) - 1;
    int dx = found.dx, dy = found.dy;
    double score = found.score;
    for (int level = top - 1; level >= 0; --level) {
        const int shift = top - level;
        const Patch patch(left[level], right[level], x << shift, y << shift, kBlock << shift);
        const int centre_x = dx * 2, centre_y = dy * 2;
        score = -2;
        for (int iy = centre_y - kRefine; iy <= centre_y + kRefine; ++iy) {
            for (int ix = centre_x - kRefine; ix <= centre_x + kRefine; ++ix) {
                const double at = patch.Score(ix, iy);
                if (at > score) score = at, dx = ix, dy = iy;
            }
        }
        if (score < kMinScore) return false;
    }
    const Patch finest(left[0], right[0], x << top, y << top, kBlock << top);
    const double offset_x = Vertex(finest.Score(dx - 1, dy), score, finest.Score(dx + 1, dy));
    const double offset_y = Vertex(finest.Score(dx, dy - 1), score, finest.Score(dx, dy + 1));
    const double side = static_cast<double>(kBlock << top);
    out = {(x << top) + side / 2, (y << top) + side / 2, dx + offset_x, dy + offset_y, score};
    return true;
}

std::vector<Gray> Pyramid(const Gray& full, int top) {
    std::vector<Gray> levels{full};
    for (int level = 1; level <= top; ++level) levels.push_back(Halve(levels.back()));
    return levels;
}

}  // namespace

Matches MatchBlocks(const Gray& left, const Gray& right) {
    Matches out;
    const int top = HalvingsFor(left.width);
    const std::vector<Gray> left_levels = Pyramid(left, top), right_levels = Pyramid(right, top);
    const Gray &small_left = left_levels[top], &small_right = right_levels[top];
    const Integral left_sums(small_left), right_sums(small_right);
    const int reach = static_cast<int>(std::lround(kReach * small_left.width));
    const int beyond = static_cast<int>(std::lround(kBeyond * small_left.width));
    const int lift = std::max(1, static_cast<int>(std::lround(kLift * small_left.width)));
    const int start_x = (small_left.width % kBlock) / 2, start_y = (small_left.height % kBlock) / 2;
    std::vector<float> grid;
    for (int y = start_y; y + kBlock <= small_left.height; y += kBlock) {
        for (int x = start_x; x + kBlock <= small_left.width; x += kBlock) {
            ++out.blocks;
            if (Detailed(Direct(small_right, x, y, kBlock), kBlock)) ++out.textured_right;
            if (!Detailed(Direct(small_left, x, y, kBlock), kBlock)) continue;
            ++out.textured;
            const Peak there = Search(small_left, small_right, right_sums, x, y, -1, reach, lift, grid);
            out.ambiguous += there.score >= kMinScore && !there.Sure();
            // The twin must find this patch again, and no other one more clearly.
            const auto twins = [&](const Peak& found, int search, int nearer_than) {
                if (!found.Sure()) return false;
                const Peak back = Search(small_right, small_left, left_sums, x - found.dx, y - found.dy, 1, search, lift, grid,
                                         nearer_than);
                return back.Sure() && std::abs(back.dx - found.dx) <= kAgree && std::abs(back.dy - found.dy) <= kAgree;
            };
            if (!twins(there, reach, INT_MIN)) {
                // Nearer than the reach, a wall up close is still the same in both eyes; other pictures are not.
                const Peak near = Search(small_left, small_right, right_sums, x, y, -1, beyond, lift, grid, reach - 1);
                out.beyond += twins(near, beyond, reach - 1);
                continue;
            }
            Match match;
            if (Refine(left_levels, right_levels, x, y, there, match)) out.good.push_back(match);
        }
    }
    return out;
}

}  // namespace judge
