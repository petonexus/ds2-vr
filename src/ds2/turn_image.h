// What the lens margin and the turn correction did to the submitted pictures. One writer (the XR thread), lifetime counters:
// the difference between two status polls gives the means of that stretch.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <string>

#include <openxr/openxr.h>

#include "core/json.h"
#include "ds2/eyes.h"
#include "ds2/smooth_projection.h"

namespace ds2 {

class TurnImage {
public:
    void Reset() {
        for (auto* count : {&frames_, &wide_, &margin_, &late_, &shifts_, &asked_, &given_, &behind_}) *count = 0;
        percent_ = 0, now_ = 0;
    }

    void Lens(const EyeLens& base, const EyeLens& drawn) {
        const auto width = [](const EyeLens& lens) { return lens.fields[0].right - lens.fields[0].left; };
        const float percent = std::max(0.f, (width(drawn) / width(base) - 1) * 100);
        ++frames_;
        if (percent > .5f) ++wide_;
        margin_ += static_cast<std::uint64_t>(percent * 1000);
        percent_ = percent;
    }

    void Backdrop() { ++behind_; }  // a frame with something behind the eyes' picture

    // SmoothProjection, counted: `asked` is what the picture's heading lacks, `given` what the lens margin allowed.
    std::optional<std::array<XrQuaternionf, 2>> Turn(const std::array<XrPosef, 2>& poses, const std::array<XrFovf, 2>& drawn,
                                                     const std::array<XrView, 2>& current, float from, TurnTarget to, XrDuration age) {
        const auto turned = SmoothProjection(poses, drawn, current, from, to.heading, age, to.oldest, to.partly);
        now_ = 0;
        const float asked = std::abs(std::remainder(to.heading - from, 360.f));
        if (asked < .05f || (asked > 6 && !turned)) return turned;
        ++late_;
        asked_ += static_cast<std::uint64_t>(asked * 1000);
        if (!turned) return turned;
        const auto &a = poses[0].orientation, &b = (*turned)[0];
        const float chord = std::hypot(std::hypot(a.x - b.x, a.y - b.y), std::hypot(a.z - b.z, a.w - b.w));
        ++shifts_;
        now_ = std::copysign(4 * std::asin(std::min(1.f, chord / 2)) * (180 / std::numbers::pi_v<float>), std::remainder(to.heading - from, 360.f));
        given_ += static_cast<std::uint64_t>(std::abs(now_) * 1000);
        return turned;
    }
    // Degrees that the last picture was turned by, with the sign of its heading.
    float given() const { return now_; }

    std::string Text() const {
        return core::Json().Add("lens_frames", frames_.load()).Add("wide_frames", wide_.load())
            .Add("margin_percent", percent_.load()).Add("margin_milli_sum", margin_.load())
            .Add("late_headings", late_.load()).Add("turn_shifts", shifts_.load())
            .Add("asked_millidegrees", asked_.load()).Add("given_millidegrees", given_.load())
            .Add("backdrops", behind_.load()).Text();
    }

private:
    std::atomic<std::uint64_t> frames_ = 0, wide_ = 0, margin_ = 0, late_ = 0, shifts_ = 0, asked_ = 0, given_ = 0, behind_ = 0;
    std::atomic<float> percent_ = 0;
    float now_ = 0;  // the writer's own
};

}  // namespace ds2
