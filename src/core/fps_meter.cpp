#include "core/fps_meter.h"

#include <algorithm>
#include <cmath>

#include "core/binocular_fit.h"

namespace core {

void FpsMeter::Observe(std::uint64_t now, std::uint64_t pairs, FpsFrame frame, bool external,
                       std::optional<std::int64_t> pair_gap_ns) {
    const bool fresh = frame != FpsFrame::Missed && pair_gap_ns.has_value();
    if (!start_ || now < last_ || now - last_ > 2000 || pairs < last_pairs_ || reading_.external != external) {
        reading_ = {.external = external};
        start_ = last_ = now;
        baseline_ = last_pairs_ = pairs;
        made_ = sent_ = 0;
        peaks_ = {};
        current_ = 0;
        have_pair_ = fresh;
        return;
    }
    last_ = now;
    last_pairs_ = pairs;
    if (frame == FpsFrame::Generated && !external) ++made_;
    if (frame != FpsFrame::Missed) ++sent_;
    if (fresh) {
        if (*pair_gap_ns <= 0) {
            peaks_ = {};
            current_ = 0;
        } else if (have_pair_) {
            // Round the OpenXR display interval. Ten seconds or more is labelled "10 s+".
            const auto ns = std::clamp<std::int64_t>(*pair_gap_ns, 500'000, 10'000'000'000);
            current_ = std::max(current_, static_cast<std::uint16_t>((ns + 500'000) / 1'000'000));
        }
        have_pair_ = true;
    }
    const auto elapsed = now - *start_;
    if (elapsed < 1000) return;
    const auto rate = [elapsed](std::uint64_t count) {
        return static_cast<std::uint16_t>(std::min(9999., std::round(1000. * static_cast<double>(count) / static_cast<double>(elapsed))));
    };
    // A generated view can also use the newest original. Adding the numbers would overstate the display rate.
    reading_ = {rate(pairs - baseline_), rate(made_), rate(sent_), true, external};
    // Leave a short hitch visible for five completed readings, without redrawing between samples.
    std::rotate(peaks_.begin(), peaks_.begin() + 1, peaks_.end());
    peaks_.back() = current_;
    reading_.peak_ms = *std::max_element(peaks_.begin(), peaks_.end());
    current_ = 0;
    start_ = now;
    baseline_ = pairs;
    made_ = sent_ = 0;
}

PanelPlane FpsCorner(const EyePair& eyes, const std::array<Frustum, 2>& fields, float aspect) {
    const auto face = Between(eyes.left.orientation, eyes.right.orientation, .5f);
    // About 17 degrees right and 12 up. The outer corner of the eye image can be hard to see through the lens.
    constexpr float distance = 1.7f, across = .31f, above = .21f, half = .125f;
    const auto centre = HeadFromEyes(eyes).position + Rotate(face, {0, 0, -distance});
    const auto right = Rotate(face, {distance, 0, 0}), up = Rotate(face, {0, distance, 0});
    // Shrink the offset with the panel on narrow or canted displays. Leave the aiming point unobstructed.
    const float scale = BinocularFit(eyes, fields, centre, right * (across + half), up * (above + half / aspect), .85f);
    const float width = 2 * distance * half * scale;
    return {{face, centre + (right * across + up * above) * scale}, width, width / aspect};
}

}  // namespace core
