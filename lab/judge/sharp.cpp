#include "sharp.h"

#include <algorithm>
#include <cmath>

namespace judge {
namespace {

constexpr double kMiddle = 0.6;  // the share of the shared columns, and of the rows, that is measured
constexpr double kFlat = 0.5;    // a region whose luma varies less than this (standard deviation, in levels) has nothing to normalise by

// Rec.709 weights on the 8-bit values as they are, with no step back to linear light: what a screen shows is measured.
double Luma(const Picture& picture, int x, int y) {
    const std::uint8_t* at = picture.rgb.data() + (static_cast<std::size_t>(y) * picture.width + x) * 3;
    return 0.2126 * at[0] + 0.7152 * at[1] + 0.0722 * at[2];
}

}  // namespace

Sharpness MeasureSharpness(const Picture& picture, double from, double to) {
    const double nothing = std::nan("");
    // The Laplacian reads a neighbour on each side, so the pixels it is taken at stay one inside the picture.
    const double margin = (1 - kMiddle) / 2;
    const int x0 = std::max(1, static_cast<int>(std::lround((from + margin * (to - from)) * picture.width)));
    const int x1 = std::min(picture.width - 1, static_cast<int>(std::lround((to - margin * (to - from)) * picture.width)));
    const int y0 = std::max(1, static_cast<int>(std::lround(margin * picture.height)));
    const int y1 = std::min(picture.height - 1, static_cast<int>(std::lround((1 - margin) * picture.height)));
    if (x1 <= x0 || y1 <= y0) return {nothing, nothing};

    double edges = 0, sum = 0, square = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const double centre = Luma(picture, x, y);
            edges += std::fabs(Luma(picture, x - 1, y) + Luma(picture, x + 1, y) + Luma(picture, x, y - 1) + Luma(picture, x, y + 1) -
                               4 * centre);
            sum += centre;
            square += centre * centre;
        }
    }
    const double count = static_cast<double>(x1 - x0) * (y1 - y0);
    const double mean = sum / count, spread = std::sqrt(std::max(0.0, square / count - mean * mean));
    return {edges / count, spread >= kFlat ? edges / count / spread : nothing};
}

void ReportSharpness(Json& metrics, const Sharpness& left, const Sharpness& right) {
    metrics.Number("sharp_left", left.laplacian).Number("sharp_right", right.laplacian)
        .Number("sharp_norm_left", left.normalised).Number("sharp_norm_right", right.normalised)
        .Number("sharp_ratio", right.normalised > 0 ? left.normalised / right.normalised : std::nan(""));
}

}  // namespace judge
