#pragma once

#include <algorithm>
#include <cmath>
#include "decima/render_settings.h"
#include "ds2/eyes.h"

namespace ds2 {

// Use exactly the same rounded input as DualViewTrial. A scale change restarts
// the pair before the renderer can use it. Do not infer a grid from the XR output.
inline unsigned CloudColumns(unsigned eye_width, unsigned eye_height, float request) noexcept {
    if (eye_width != 1536 || eye_height != 1728 || !(request >= .5f && request <= 1.f)) return 0;
    const auto scale = decima::SnapEyeScale(request, 3072, 1728);
    const int width = decima::DrawnLength(3072, scale);
    return width >= 1840 && width % 16 == 0 ? static_cast<unsigned>(width / 2) : 0;
}

// The cloud picture is half scale and a copy can only start at an integer column.
// For mirror fields [-A,B] and [-B,A], the source column is N*B/(A+B), where N
// is one eye's raster width. Lock the target column to the tracked lens, not each
// frame's turn estimate. Grow just the shorter side of that constraint. The two
// frusta must be recorded and submitted together. The true eye poses stay unchanged.
inline EyeLens AlignCloudGrid(const EyeLens& base, const EyeLens& drawn, unsigned columns, core::Quat={}) noexcept {
    const auto mirrored=[](const EyeLens& lens) {
        const auto &l=lens.fields[0], &r=lens.fields[1];
        return l.left<-.1f && l.left>-3 && l.right>.1f && l.right<3 &&
               l.down<-.1f && l.down>-3 && l.up>.1f && l.up<3 &&
               l.left==-r.right && l.right==-r.left && l.up==r.up && l.down==r.down;
    };
    if (columns<920 || columns>1536 || columns%8 || !(base.separation>=.04f && base.separation<=.085f) ||
        base.separation!=drawn.separation || !mirrored(base) || !mirrored(drawn)) return drawn;
    const auto &b=base.fields[0], &f=drawn.fields[0];
    if (b.left<f.left || b.right>f.right || b.down<f.down || b.up>f.up) return drawn;
    const double width=static_cast<double>(b.right)-b.left;
    const double target=std::round(columns*static_cast<double>(b.right)/width);
    const double active=static_cast<double>(f.right)-f.left;
    const double raw=columns*static_cast<double>(f.right)/active;
    if (target<columns*.35 || target>columns*.65 || std::abs(target-raw)>.5001 ||
        std::abs(target-raw)<.0001) return drawn;
    const double budget=1.149998*width-active;
    if (budget<=0) return drawn;
    // The fast guard can spend up to 3.85/90 of the base width per display
    // tick even in a shallow turn. Reserve space to unwind the correction
    // before the last column is needed. Each complete tick of headroom admits
    // 0.118 source pixels. In the partial tick use only the shift which fits
    // the remainder. This is continuous at each boundary and independent of
    // the sign of the turn, the pose history and the ordering of the eyes.
    const double stride=width*(3.85/90.+.00002);
    const double ticks=std::floor(budget/stride);
    const double remainder=budget-ticks*stride;
    const double side=target<raw ? raw : columns-raw;
    constexpr double step=.118;
    const double allowed=ticks*step+std::min(step,side*remainder/(active+remainder));
    const double blend=std::min(1.,allowed/std::abs(target-raw));
    EyeLens result=drawn;
    auto &l=result.fields[0], &r=result.fields[1];
    if (target<raw) {
        const auto need=static_cast<double>(f.right)*(columns-target)/target;
        l.left=static_cast<float>(f.left-std::min((need+f.left)*blend,budget));
        r.right=-l.left;
    } else {
        const auto need=-static_cast<double>(f.left)*target/(columns-target);
        l.right=static_cast<float>(f.right+std::min((need-f.right)*blend,budget));
        r.left=-l.right;
    }
    return mirrored(result) ? result : drawn;
}

}  // namespace ds2
