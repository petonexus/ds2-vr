#include "pair.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "blocks.h"
#include "sharp.h"

namespace judge {
namespace {

constexpr double kFlat = 0.001;              // a disparity below this fraction of the width is none (1 px at 1032)
constexpr double kOffLevel = 2.0 / 1032.0;   // a vertical offset above this fraction of the width is a defect
constexpr int kMinBlocks = 40;
constexpr int kMinCells = 5;
constexpr int kCellColumns = 8, kCellRows = 3;
constexpr int kCellBlocks = 2;               // good blocks a cell needs to count as covered
constexpr double kMajority = 0.5;
constexpr double kNearShare = 0.2;           // in the open most of the view is too far to show any depth: this much in front,
constexpr double kBehindShare = 0.05;        // with no more than this behind, is still a clear order
constexpr double kMuchBrighter = 1.4;        // one eye this many times brighter than the other is a defect (good pairs: 1.2)
constexpr double kBrightEnough = 16.0;       // the brighter eye must have a mean level this high to count: dark pictures are noise
constexpr int kPlenty = 150;                 // textured blocks in an eye that make a lack of twins mean something
constexpr double kTwinShare = 0.05;          // the share of an eye's textured blocks that must have a twin in the other eye
constexpr double kRepeating = 0.8;           // the share of ambiguous blocks from which the picture is a pattern that repeats

// NaN when there is nothing to measure, which the answer writes as null.
double Percentile(std::vector<double> values, double fraction) {
    if (values.empty()) return std::nan("");
    std::sort(values.begin(), values.end());
    const double at = fraction * static_cast<double>(values.size() - 1);
    const std::size_t low = static_cast<std::size_t>(at);
    const std::size_t high = std::min(low + 1, values.size() - 1);
    return values[low] + (values[high] - values[low]) * (at - static_cast<double>(low));
}

struct Spread {
    double p10 = 0, median = 0, p90 = 0;
};

Spread SpreadOf(const std::vector<double>& values) {
    return {Percentile(values, 0.1), Percentile(values, 0.5), Percentile(values, 0.9)};
}

// Where the left eye's ray to a patch and the right eye's ray to the same patch point, as tangents of the angle from
// straight ahead: the left one minus the right one. It is positive for everything in front of the eyes, whatever the
// lenses add to the pixels.
double Angular(const Lens& lens, const Match& match, double width) {
    const double left = -lens.left_eye_left + match.x / width * (lens.left_eye_left + lens.left_eye_right);
    const double right = -lens.right_eye_left + (match.x - match.dx) / width * (lens.right_eye_left + lens.right_eye_right);
    return left - right;
}

// The columns of each picture, as fractions of its width, that look at the same part of the world through the lenses.
struct Columns {
    double from = 0, to = 1;
};

std::pair<Columns, Columns> Shared(const Lens& lens) {
    const double low = std::max(-lens.left_eye_left, -lens.right_eye_left);
    const double high = std::min(lens.left_eye_right, lens.right_eye_right);
    if (high <= low) return {};
    const auto of = [&](double to_left, double to_right) {
        return Columns{(low + to_left) / (to_left + to_right), (high + to_left) / (to_left + to_right)};
    };
    return {of(lens.left_eye_left, lens.left_eye_right), of(lens.right_eye_left, lens.right_eye_right)};
}

double MeanOver(const Gray& gray, Columns columns) {
    const int from = static_cast<int>(std::lround(columns.from * gray.width));
    const int to = std::max(from + 1, static_cast<int>(std::lround(columns.to * gray.width)));
    std::uint64_t total = 0;
    for (int y = 0; y < gray.height; ++y) {
        for (const std::uint8_t* at = gray.row(y) + from; at < gray.row(y) + to; ++at) total += *at;
    }
    return static_cast<double>(total) / (static_cast<double>(to - from) * gray.height);
}

struct Depth {
    Spread pixels, tangents;
    double vertical = 0, vertical_size = 0;  // the middle offset, and the middle size of the offsets
    double positive = 0, negative = 0;       // shares of the good blocks that lie in front of, or behind, the eyes
    int cells = 0;
};

Depth Measure(const Matches& found, int width, int height, const Lens& lens) {
    Depth depth;
    std::vector<double> pixels, tangents, offsets, sizes;
    std::vector<int> per_cell(kCellColumns * kCellRows, 0);
    const double tolerance = kFlat * (lens.left_eye_left + lens.left_eye_right + lens.right_eye_left + lens.right_eye_right) / 2;
    int in_front = 0, behind = 0;
    for (const Match& match : found.good) {
        const double angle = Angular(lens, match, width);
        pixels.push_back(match.dx);
        tangents.push_back(angle);
        offsets.push_back(match.dy);
        sizes.push_back(std::fabs(match.dy));
        in_front += angle > tolerance;
        behind += angle < -tolerance;
        const int column = std::min(kCellColumns - 1, static_cast<int>(match.x / width * kCellColumns));
        const int row = std::min(kCellRows - 1, static_cast<int>(match.y / height * kCellRows));
        ++per_cell[static_cast<std::size_t>(row) * kCellColumns + column];
    }
    depth.pixels = SpreadOf(pixels);
    depth.tangents = SpreadOf(tangents);
    depth.vertical = Percentile(offsets, 0.5);
    depth.vertical_size = Percentile(sizes, 0.5);
    const double count = std::max<double>(1, static_cast<double>(found.good.size()));
    depth.positive = in_front / count;
    depth.negative = behind / count;
    depth.cells = static_cast<int>(std::count_if(per_cell.begin(), per_cell.end(), [](int n) { return n >= kCellBlocks; }));
    return depth;
}

std::string Fixed(double value, int digits = 1) {
    char text[32];
    std::snprintf(text, sizeof text, "%.*f", digits, value);
    return text;
}

void Report(Json& metrics, const Matches& found, const Depth& depth, int width) {
    const double w = width;
    metrics.Number("blocks", found.blocks).Number("textured_blocks", found.textured)
        .Number("textured_blocks_right", found.textured_right).Number("ambiguous_blocks", found.ambiguous)
        .Number("beyond_blocks", found.beyond)
        .Number("good_blocks", static_cast<double>(found.good.size())).Number("cells_covered", depth.cells)
        .Number("disparity_px_p10", depth.pixels.p10).Number("disparity_px_median", depth.pixels.median)
        .Number("disparity_px_p90", depth.pixels.p90)
        .Number("disparity_frac_p10", depth.pixels.p10 / w).Number("disparity_frac_median", depth.pixels.median / w)
        .Number("disparity_frac_p90", depth.pixels.p90 / w)
        .Number("disparity_tan_p10", depth.tangents.p10).Number("disparity_tan_median", depth.tangents.median)
        .Number("disparity_tan_p90", depth.tangents.p90)
        .Number("depth_in_front", depth.positive).Number("depth_behind", depth.negative)
        .Number("vertical_px_median", depth.vertical).Number("vertical_px_size", depth.vertical_size)
        .Number("vertical_px_limit", kOffLevel * w);
}

}  // namespace

Verdict JudgePair(const PairRequest& request) {
    const Eyes& now = *request.now;
    Json metrics;
    if (auto stop = CheckSizes(now, {request.control, request.previous}, metrics)) return *stop;
    const Gray left = ToGray(now.left), right = ToGray(now.right);
    if (auto stop = CheckBrightness(Mean(left), Mean(right), metrics)) return *stop;
    if (now.left.Identical(now.right)) return Failed("the same picture in both eyes", metrics);

    if (request.previous) {
        const bool left_frozen = now.left.Identical(request.previous->left);
        const bool right_frozen = now.right.Identical(request.previous->right);
        metrics.Number("frozen_left", left_frozen).Number("frozen_right", right_frozen);
        if (left_frozen && right_frozen) return Failed("the picture is frozen: both eyes are what they were", metrics);
        if (left_frozen || right_frozen) {
            return Failed(std::string("the ") + (left_frozen ? "left" : "right") + " eye is frozen: it is what it was", metrics);
        }
    }

    const Lens lens = request.lens.value_or(Lens{});
    metrics.Text("lens", request.lens ? "given" : "assumed equal and centred");
    const auto [left_columns, right_columns] = Shared(lens);
    // Before any verdict that follows, so that a pair that cannot be judged still says how sharp its eyes are.
    ReportSharpness(metrics, MeasureSharpness(now.left, left_columns.from, left_columns.to),
                    MeasureSharpness(now.right, right_columns.from, right_columns.to));
    const double seen_left = MeanOver(left, left_columns), seen_right = MeanOver(right, right_columns);
    const double brighter = std::max(seen_left, seen_right), darker = std::max(1.0, std::min(seen_left, seen_right));
    metrics.Number("brightness_shared_left", seen_left).Number("brightness_shared_right", seen_right)
        .Number("brightness_ratio", brighter / darker);
    if (brighter >= kBrightEnough && brighter > kMuchBrighter * darker) {
        return Failed(std::string("one eye is much brighter: the ") + (seen_left > seen_right ? "left" : "right") + " eye is " +
                          Fixed(brighter / darker, 2) + " times the other where both see the same part of the world",
                      metrics);
    }
    const int width = now.left.width, height = now.left.height;
    const Matches found = MatchBlocks(left, right);
    const Depth depth = Measure(found, width, height, lens);
    Report(metrics, found, depth, width);
    if (request.control) {
        const Matches before = MatchBlocks(ToGray(request.control->left), ToGray(request.control->right));
        const Depth control = Measure(before, width, height, lens);
        metrics.Number("control_good_blocks", static_cast<double>(before.good.size()))
            .Number("control_disparity_px_median", control.pixels.median)
            .Number("control_vertical_px_median", control.vertical);
    }

    const int good = static_cast<int>(found.good.size());
    // Detail in both eyes and hardly any of it in the other eye: they show different things. A pattern that repeats is not
    // that: every patch has several twins, and none can be told from the others.
    const bool repeating = found.ambiguous >= kRepeating * found.textured;
    if (found.textured >= kPlenty && found.textured_right >= kPlenty && good < kTwinShare * found.textured && !repeating) {
        // Twins nearer than the search reaches: the eyes show the same thing, a wall or a body right in front of them.
        if (found.beyond >= kTwinShare * found.textured && found.beyond > good) {
            return Unknown("the view is blocked up close, nearer than the judge measures: " + std::to_string(found.beyond) +
                               " blocks are found only beyond its reach, " + std::to_string(good) + " within it",
                           metrics);
        }
        return Failed("the eyes do not show the same thing: " + std::to_string(good) + " of " + std::to_string(found.textured) +
                          " blocks with detail in the left eye are found in the right one",
                      metrics);
    }
    if (good < kMinBlocks || depth.cells < kMinCells) {
        return Unknown("too little to measure: " + std::to_string(good) + " good blocks in " + std::to_string(depth.cells) +
                           " cells of " + std::to_string(kCellColumns * kCellRows) + ", of " +
                           std::to_string(found.textured) + " blocks with detail",
                       metrics);
    }
    const double tan_width = (lens.left_eye_left + lens.left_eye_right + lens.right_eye_left + lens.right_eye_right) / 2;
    const bool same_pixels = std::max(std::fabs(depth.pixels.p10), std::fabs(depth.pixels.p90)) <= kFlat * width;
    const bool same_rays = std::max(std::fabs(depth.tangents.p10), std::fabs(depth.tangents.p90)) <= kFlat * tan_width;
    if (same_pixels || same_rays) return Failed("the same picture in both eyes: no disparity anywhere", metrics);
    if (depth.vertical_size > kOffLevel * width) {
        return Failed("the eyes do not line up vertically: " + Fixed(depth.vertical_size) + " px apart in the middle, " +
                          Fixed(kOffLevel * width) + " allowed",
                      metrics);
    }
    if (depth.negative > kMajority) return Failed("the eyes are swapped or the depth is inverted", metrics);
    if (depth.positive < kMajority && (depth.positive < kNearShare || depth.negative > kBehindShare)) {
        return Unknown("the order of depth is not clear: " + Fixed(100 * depth.positive, 0) + "% of the blocks are in front", metrics);
    }
    return Passed(std::to_string(good) + " good blocks in " + std::to_string(depth.cells) + " cells, disparity " +
                      Fixed(depth.pixels.p10) + " to " + Fixed(depth.pixels.p90) + " px, " + Fixed(depth.vertical_size, 2) +
                      " px off vertically",
                  metrics);
}

}  // namespace judge
