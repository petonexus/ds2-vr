// How sharp each eye's picture is, so that two ways of drawing the same view (the DLSS input scale, say) or the two eyes can be
// compared in numbers. Only comparable between pictures of the same size: the same detail covers more pixels in a larger one.
#pragma once

#include "json.h"
#include "picture.h"

namespace judge {

struct Sharpness {
    double laplacian = 0;   // mean absolute value of the 3 x 3 Laplacian of the luma (0 to 255) over the region
    double normalised = 0;  // that divided by the standard deviation of the luma there, so that exposure counts less
};

// The middle of the columns `from` to `to` (fractions of the width) and of the rows: the edges of the picture and of the lens
// hold black and borders, which would count as the sharpest thing in it. A region with no luma to measure gives NaN.
Sharpness MeasureSharpness(const Picture& picture, double from, double to);

// sharp_left, sharp_right, sharp_norm_left, sharp_norm_right and sharp_ratio, which is the normalised left over the normalised
// right: under 1 when the left eye is the blurrier one. Null where a number could not be made.
void ReportSharpness(Json& metrics, const Sharpness& left, const Sharpness& right);

}  // namespace judge
