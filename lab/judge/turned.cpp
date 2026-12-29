#include "turned.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace judge {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kAllowed = 0.3;       // degrees of error allowed, and this share of the turn on top
constexpr double kAllowedShare = 0.03;
constexpr double kMatch = 0.85;        // correlation a patch needs to count as found again
constexpr double kDetail = 1.0;        // levels from pixel to pixel, on average, that a patch needs to be followed at all:
                                       // a smooth glow or the sky's gradient matches itself anywhere
constexpr double kMargin = 4.0;        // degrees searched beyond no turn at all and twice the head's
constexpr int kMinBoxes = 3;           // patches found again that each eye needs
constexpr int kMinParts = 2;           // and that the sky or the far ground needs to be judged on its own
constexpr int kCoarse = 520, kFine = 1100;  // widest copy searched first, and then the widest the turn is refined on
constexpr double kSky[] = {0.06, 0.14, 0.22}, kFar[] = {0.30, 0.38, 0.46};  // centres of rows, fractions of the height
constexpr double kColumns[] = {0.25, 0.5, 0.75};                             // centres of columns, fractions of the width
constexpr double kBoxWidth = 0.2, kBoxHeight = 0.07;

double Radians(double degrees) { return degrees * kPi / 180; }

// One eye's picture at one size: pixels to the tangents of the angles from straight ahead, right and up, and back.
struct Pinhole {
    double left, right, up, down;
    int width, height;
    double U(double x) const { return -left + (x + 0.5) / width * (left + right); }
    double V(double y) const { return up - (y + 0.5) / height * (up + down); }
    double X(double u) const { return (u + left) / (left + right) * width - 0.5; }
    double Y(double v) const { return (up - v) / (up + down) * height - 0.5; }
};

struct Patch {
    std::vector<double> u, v, value;
    double mean = 0, spread = 0, detail = 0;
};

Patch Cut(const Gray& gray, const Pinhole& lens, double cx, double cy) {
    Patch patch;
    const int w = static_cast<int>(kBoxWidth * gray.width), h = static_cast<int>(kBoxHeight * gray.height);
    const int x0 = static_cast<int>(cx * gray.width) - w / 2, y0 = static_cast<int>(cy * gray.height) - h / 2;
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x < x0 + w; ++x) {
            patch.u.push_back(lens.U(x)), patch.v.push_back(lens.V(y)), patch.value.push_back(gray.row(y)[x]);
        }
    }
    double s = 0, ss = 0, steps = 0;
    for (const double value : patch.value) s += value, ss += value * value;
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x + 1 < x0 + w; ++x) steps += std::abs(gray.row(y)[x + 1] - gray.row(y)[x]);
    }
    const double n = static_cast<double>(patch.value.size());
    patch.mean = s / n;
    patch.spread = std::sqrt(std::max(0.0, ss / n - patch.mean * patch.mean));
    patch.detail = steps / (static_cast<double>(w - 1) * h);
    return patch;
}

// How well the patch, carried by a turn of `degrees` to the left, matches `now`; -2 when part of it leaves the picture.
double Score(const Patch& patch, const Gray& now, const Pinhole& lens, double degrees) {
    const double c = std::cos(Radians(degrees)), s = std::sin(Radians(degrees));
    double sb = 0, sbb = 0, sab = 0;
    for (std::size_t i = 0; i < patch.value.size(); ++i) {
        const double across = c - patch.u[i] * s;
        if (across < 0.1) return -2;
        const double x = lens.X((patch.u[i] * c + s) / across), y = lens.Y(patch.v[i] / across);
        const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
        if (ix < 0 || iy < 0 || ix + 1 >= now.width || iy + 1 >= now.height) return -2;
        const double fx = x - ix, fy = y - iy;
        const std::uint8_t* top = now.row(iy) + ix;
        const std::uint8_t* bottom = now.row(iy + 1) + ix;
        const double b = (top[0] * (1 - fx) + top[1] * fx) * (1 - fy) + (bottom[0] * (1 - fx) + bottom[1] * fx) * fy;
        sb += b, sbb += b * b, sab += (patch.value[i] - patch.mean) * b;
    }
    const double n = static_cast<double>(patch.value.size());
    const double spread = std::sqrt(std::max(0.0, sbb / n - (sb / n) * (sb / n)));
    return spread > 0 && patch.spread > 0 ? sab / n / (spread * patch.spread) : 0;
}

struct Level {
    Gray before, now;
    Pinhole lens;
};

Level At(const Gray& before, const Gray& now, Pinhole lens, int widest) {
    int halvings = 0;
    while ((before.width >> halvings) > widest) ++halvings;
    Level level{Halve(before, halvings), Halve(now, halvings), lens};
    level.lens.width = level.before.width, level.lens.height = level.before.height;
    return level;
}

// Degrees that the content of one patch turned between the two pictures, or NaN when it was not found again or would
// have left the picture with the head's turn. It is searched on a small copy between no turn and twice the head's, then
// refined on a larger one.
double PatchTurn(const Level& coarse, const Level& fine, double cx, double cy, double yaw) {
    const Patch small = Cut(coarse.before, coarse.lens, cx, cy);
    if (small.detail < kDetail || Score(small, coarse.now, coarse.lens, yaw) < -1) return std::nan("");
    const double step = (coarse.lens.left + coarse.lens.right) / coarse.lens.width * 180 / kPi;  // about a pixel
    const double lo = std::min(0.0, yaw) - kMargin, hi = std::max(0.0, 2 * yaw) + kMargin;
    double best = -2, at = 0;
    for (double turn = lo; turn <= hi; turn += step) {
        const double score = Score(small, coarse.now, coarse.lens, turn);
        if (score > best) best = score, at = turn;
    }
    if (best < kMatch || at - lo < step || hi - at < step) return std::nan("");
    const Patch large = Cut(fine.before, fine.lens, cx, cy);
    const double fine_step = step * coarse.lens.width / fine.lens.width / 2;
    double top = -2, place = at;
    for (double turn = at - 2 * step; turn <= at + 2 * step; turn += fine_step) {
        const double score = Score(large, fine.now, fine.lens, turn);
        if (score > top) top = score, place = turn;
    }
    const double before = Score(large, fine.now, fine.lens, place - fine_step), after = Score(large, fine.now, fine.lens, place + fine_step);
    const double bend = before - 2 * top + after;
    if (top < kMatch || before < -1 || after < -1) return std::nan("");
    return place + (bend < 0 ? 0.5 * (before - after) / bend * fine_step : 0);
}

double Median(std::vector<double> values) {
    if (values.empty()) return std::nan("");
    std::sort(values.begin(), values.end());
    const std::size_t half = values.size() / 2;
    return values.size() % 2 ? values[half] : (values[half - 1] + values[half]) / 2;
}

struct Seen {
    std::vector<double> sky, far;
    double all() const {
        std::vector<double> both = sky;
        both.insert(both.end(), far.begin(), far.end());
        return Median(both);
    }
    int count() const { return static_cast<int>(sky.size() + far.size()); }
};

Seen Follow(const Picture& before_picture, const Picture& now_picture, const Pinhole& lens, double yaw) {
    const Gray before = ToGray(before_picture), now = ToGray(now_picture);
    const Level coarse = At(before, now, lens, kCoarse), fine = At(before, now, lens, kFine);
    Seen seen;
    for (const double cx : kColumns) {
        for (const double cy : kSky) {
            if (const double turn = PatchTurn(coarse, fine, cx, cy, yaw); std::isfinite(turn)) seen.sky.push_back(turn);
        }
        for (const double cy : kFar) {
            if (const double turn = PatchTurn(coarse, fine, cx, cy, yaw); std::isfinite(turn)) seen.far.push_back(turn);
        }
    }
    return seen;
}

std::string Fixed(double value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.1f", value);
    return text;
}

}  // namespace

Verdict JudgeTurn(const TurnRequest& request) {
    Json metrics;
    if (auto stop = CheckSizes(*request.now, {request.before}, metrics)) return *stop;
    const Eyes &now = *request.now, &before = *request.before;
    if (auto stop = CheckBrightness(Mean(ToGray(now.left)), Mean(ToGray(now.right)), metrics)) return *stop;
    const Lens& lens = request.lens;
    const int width = now.left.width, height = now.left.height;
    // Square pixels around the middle row, unless told otherwise.
    const double half = (lens.left_eye_left + lens.left_eye_right) / width * height / 2;
    const double up = request.up > 0 ? request.up : half, down = request.down > 0 ? request.down : half;
    const Seen left = Follow(before.left, now.left, {lens.left_eye_left, lens.left_eye_right, up, down, width, height}, request.yaw);
    const Seen right = Follow(before.right, now.right, {lens.right_eye_left, lens.right_eye_right, up, down, width, height}, request.yaw);
    const double allowed = kAllowed + kAllowedShare * std::fabs(request.yaw);
    metrics.Number("yaw", request.yaw).Number("allowed", allowed)
        .Number("left_deg", left.all()).Number("left_sky_deg", Median(left.sky)).Number("left_far_deg", Median(left.far))
        .Number("left_boxes", left.count())
        .Number("right_deg", right.all()).Number("right_sky_deg", Median(right.sky)).Number("right_far_deg", Median(right.far))
        .Number("right_boxes", right.count());
    const std::string turn = " while the head turned " + Fixed(request.yaw) + " degrees";
    using Named = std::pair<const char*, const Seen*>;
    for (const auto& [name, eye] : {Named{"left", &left}, Named{"right", &right}}) {
        if (eye->count() < kMinBoxes) {
            return Unknown(std::string("too little far detail to follow in the ") + name + " eye: " + std::to_string(eye->count()) +
                               " patches found again",
                           metrics);
        }
    }
    for (const auto& [name, eye] : {Named{"left", &left}, Named{"right", &right}}) {
        using Part = std::pair<const char*, const std::vector<double>*>;
        for (const auto& [part, values] : {Part{"sky", &eye->sky}, Part{"far ground", &eye->far}}) {
            const double moved = Median(*values);
            if (static_cast<int>(values->size()) >= kMinParts && std::fabs(moved - request.yaw) > allowed) {
                return Failed(std::string("the ") + part + " of the " + name + " eye moved " + Fixed(moved) + " degrees" + turn, metrics);
            }
        }
        if (std::fabs(eye->all() - request.yaw) > allowed) {
            return Failed(std::string("far things in the ") + name + " eye moved " + Fixed(eye->all()) + " degrees" + turn, metrics);
        }
    }
    if (std::fabs(left.all() - right.all()) > allowed) {
        return Failed("the eyes disagree: far things moved " + Fixed(left.all()) + " degrees in the left eye and " +
                          Fixed(right.all()) + " in the right",
                      metrics);
    }
    return Passed("far things moved " + Fixed(left.all()) + " degrees in the left eye and " + Fixed(right.all()) +
                      " in the right" + turn,
                  metrics);
}

}  // namespace judge
