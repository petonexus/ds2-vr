#include "same.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace judge {
namespace {

constexpr int kTile = 16;              // pixels on a side, on a copy at most 320 wide
constexpr double kSigmas = 6;          // how far above the middle of the control a tile must be to be clearly above it
constexpr double kLeastSpread = 0.5;   // a control quieter than this is not quieter: levels, as a spread
constexpr double kMostLimit = 8.0;     // above this the control is too loud for a match to mean anything
constexpr double kClearShare = 0.05;   // under a control that loud, this share of the tiles must still rise above it to differ
constexpr double kMostNoisy = 0.2;     // the share of tiles the control may flag itself before it says nothing
constexpr double kQuietLimit = 3.0;    // without a control: the most any tile may differ for the eyes to match
constexpr double kGross = 16.0;        // without a control: from here a difference is no noise of any scene
constexpr double kLeastDetail = 3.0;   // a tile flatter than this (standard deviation, in levels) shows little
constexpr double kDetailShare = 0.25;  // the share of tiles that must show detail for a match to mean anything
constexpr double kMadToSigma = 1.4826; // the spread of a normal distribution that has this median absolute deviation
constexpr int kWorst = 3;

struct Tile {
    int column, row;
    double difference;  // mean absolute difference between the eyes, in levels
    double signed_difference;  // left minus right
    double detail;      // standard deviation of the left eye
};

struct Grid {
    int columns = 0, rows = 0, scale = 1;  // scale: pixels of the picture for each pixel of the small copy
    std::vector<Tile> tiles;
};

Grid TilesOf(const Eyes& eyes) {
    const int halvings = HalvingsFor(eyes.left.width);
    const Gray left = Halve(ToGray(eyes.left), halvings), right = Halve(ToGray(eyes.right), halvings);
    Grid grid;
    grid.scale = 1 << halvings;
    grid.columns = left.width / kTile;
    grid.rows = left.height / kTile;
    for (int row = 0; row < grid.rows; ++row) {
        for (int column = 0; column < grid.columns; ++column) {
            double absolute = 0, signed_sum = 0, sum = 0, square = 0;
            for (int y = row * kTile; y < (row + 1) * kTile; ++y) {
                for (int x = column * kTile; x < (column + 1) * kTile; ++x) {
                    const double a = left.row(y)[x], b = right.row(y)[x];
                    absolute += std::fabs(a - b);
                    signed_sum += a - b;
                    sum += a;
                    square += a * a;
                }
            }
            const double count = kTile * kTile;
            const double mean = sum / count;
            grid.tiles.push_back({column, row, absolute / count, signed_sum / count,
                                  std::sqrt(std::max(0.0, square / count - mean * mean))});
        }
    }
    return grid;
}

double Median(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    const std::size_t middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2;
}

struct Noise {
    double median = 0, spread = 0, limit = 0;
};

// The middle of the differences and their median absolute deviation: a few wild tiles move neither.
Noise NoiseOf(const Grid& grid) {
    std::vector<double> differences;
    for (const Tile& tile : grid.tiles) differences.push_back(tile.difference);
    Noise noise;
    noise.median = Median(differences);
    for (double& value : differences) value = std::fabs(value - noise.median);
    noise.spread = std::max(kLeastSpread, kMadToSigma * Median(differences));
    noise.limit = noise.median + kSigmas * noise.spread;
    return noise;
}

std::string Place(const Grid& grid, const Tile& tile) {
    static const char* const rows[] = {"top", "middle", "bottom"};
    static const char* const columns[] = {"left", "centre", "right"};
    const int row = std::min(2, tile.row * 3 / grid.rows), column = std::min(2, tile.column * 3 / grid.columns);
    return row == 1 && column == 1 ? "centre" : std::string(rows[row]) + " " + columns[column];
}

Json Describe(const Grid& grid, const Tile& tile) {
    const int size = kTile * grid.scale;
    return Json().Number("x", tile.column * size).Number("y", tile.row * size).Number("size", size)
        .Text("place", Place(grid, tile)).Number("difference", tile.difference)
        .Number("left_minus_right", tile.signed_difference);
}

std::string Fixed(double value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.1f", value);
    return text;
}

}  // namespace

Verdict JudgeSame(const SameRequest& request) {
    const Eyes& now = *request.now;
    Json metrics;
    if (auto stop = CheckSizes(now, {request.control}, metrics)) return *stop;
    if (auto stop = CheckBrightness(Mean(ToGray(now.left)), Mean(ToGray(now.right)), metrics)) return *stop;

    const Grid grid = TilesOf(now);
    if (grid.columns < 4 || grid.rows < 4) return Unknown("the pictures are too small to compare in tiles", metrics);
    const auto detailed = std::count_if(grid.tiles.begin(), grid.tiles.end(), [](const Tile& t) { return t.detail >= kLeastDetail; });
    metrics.Number("tiles", static_cast<double>(grid.tiles.size())).Number("tiles_with_detail", static_cast<double>(detailed));
    if (static_cast<double>(detailed) < kDetailShare * static_cast<double>(grid.tiles.size())) {
        return Unknown("too little detail to compare: matching flat pictures proves nothing", metrics);
    }

    Noise noise{0, kLeastSpread, kQuietLimit};
    std::vector<bool> ignored(grid.tiles.size(), false);
    if (request.control) {
        const Grid before = TilesOf(*request.control);
        noise = NoiseOf(before);
        int noisy = 0;
        for (std::size_t i = 0; i < before.tiles.size(); ++i) {
            ignored[i] = before.tiles[i].difference > noise.limit;  // flickers by itself: no evidence either way
            noisy += ignored[i];
        }
        metrics.Text("control", "given").Number("noise_median", noise.median).Number("noise_spread", noise.spread)
            .Number("limit", noise.limit).Number("tiles_ignored", noisy);
        if (noisy > kMostNoisy * static_cast<double>(grid.tiles.size())) {
            return Unknown("the control pair differs in " + std::to_string(noisy) + " of " + std::to_string(grid.tiles.size()) +
                               " tiles by itself: too unstable to tell",
                           metrics);
        }
    } else {
        metrics.Text("control", "none").Number("limit", noise.limit);
    }

    std::vector<const Tile*> worst;
    for (std::size_t i = 0; i < grid.tiles.size(); ++i) {
        if (!ignored[i]) worst.push_back(&grid.tiles[i]);
    }
    std::sort(worst.begin(), worst.end(), [](const Tile* a, const Tile* b) { return a->difference > b->difference; });
    const int over = static_cast<int>(std::count_if(worst.begin(), worst.end(), [&](const Tile* t) { return t->difference > noise.limit; }));
    std::vector<Json> places;
    for (std::size_t i = 0; i < worst.size() && i < kWorst; ++i) places.push_back(Describe(grid, *worst[i]));
    metrics.Number("tiles_over", over).List("worst_tiles", places);

    // A scene that moves a lot hides small differences, so it can never pass. It does not excuse large ones.
    if (noise.limit > kMostLimit && over < kClearShare * static_cast<double>(worst.size())) {
        return Unknown("the control pair is too noisy to tell: limit " + Fixed(noise.limit) + " levels", metrics);
    }
    if (over == 0) return Passed("both pictures match in every tile: the worst differs by " + Fixed(worst.empty() ? 0 : worst[0]->difference) +
                                     " levels, noise limit " + Fixed(noise.limit),
                                 metrics);
    const Tile& top = *worst[0];
    if (!request.control && top.difference < kGross) {
        return Unknown("the pictures differ by " + Fixed(top.difference) + " levels in the " + Place(grid, top) +
                           ", and there is no control pair to say whether that is noise",
                       metrics);
    }
    return Failed("the eyes differ in " + std::to_string(over) + " tiles, worst in the " + Place(grid, top) + ": left minus right is " +
                      Fixed(top.signed_difference) + " levels, " + Fixed(top.difference) + " apart where " + Fixed(noise.limit) + " is noise",
                  metrics);
}

}  // namespace judge
