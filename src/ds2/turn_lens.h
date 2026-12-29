// Horizontal head rotation can expose the side of a reprojected image. Grow
// only the field actually rendered and submitted, leaving the eye poses alone.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "ds2/eyes.h"

namespace ds2 {

class TurnLens {
    // About 7 degrees/s. Standing sway and tracking noise stay below it and keep the full resolution.
    // A picture three 90 Hz pulses old then misses at most a quarter of a degree at the edge.
    static constexpr float kTurning = .12f;
    static constexpr float kGeneratedSpan = .1f;  // three cycles of 30 pairs/s
    // At that span the margin starts with 4% of the width. A head that pans at about 7 degrees/s crosses the limit several
    // times a second, and each time the whole picture would change its scale between two frames that OFXR compares.
    static constexpr float kHold = .07f, kGeneratedHold = .5f;

public:
    // A yaw around world up also rolls the picture in a tilted headset.
    // Cover both signs of the measured angular step. Rendering and submission
    // still use the tracked pose, never a future or interpolated head.
    // `generated`: OFXR takes about 30 pairs/s, one or two of its cycles old, and shows them a cycle later while it makes up
    // the frames between. The same angular limit and 15% budget apply. Its layer keeps the pose and field of each source frame.
    EyeLens FromHead(const EyeLens& base, core::Quat orientation, std::int64_t time, bool tracked, std::int64_t age_ns = 0,
                     bool generated = false) {
        const auto [x, y, z, w] = orientation;
        if (!tracked || time <= 0 || !(std::abs(x*x + y*y + z*z + w*w - 1) < .001f)) {
            *this = {};
            return base;
        }
        const auto old = tilt_;
        const auto forward = core::Rotate(orientation, {0,0,-1});
        // During actual projection a 90 Hz display can need the last pair for a
        // third tick. Only budget the time observed between two tracked views.
        // An old image after a stall gives no useful measure of this interval.
        const float span = generated ? kGeneratedSpan : age_ns > 0 && age_ns <= 55'000'000
            ? std::clamp(static_cast<float>(age_ns)*1.e-9f, 1.f/45, 1.f/30) : 1.f/45;
        auto drawn = For(base, forward, time, tracked);
        tilt_ = {time, orientation};
        if (!old.time || time <= old.time) return drawn;
        const auto valid=[](const EyeLens& lens) {
            for (const auto& f : lens.fields)
                if (!(f.left > -3 && f.left < -.1f && f.right > .1f && f.right < 3 &&
                      f.up > .1f && f.up < 3 && f.down < -.1f && f.down > -3)) return false;
            return true;
        };
        if (!valid(base)) return drawn;
        if (time - old.time > 55'000'000) {
            // Never estimate angular speed through a missed sample. Retain only the
            // dimensionless support for the current lens, not a pose, epoch or IPD.
            if (!old.moving || time - old.moving > 170'000'000 || old.interrupted) return drawn;
            tilt_.x = old.x;
            tilt_.y = old.y;
            tilt_.late_x = old.late_x;
            tilt_.late_y = old.late_y;
            tilt_.interrupted = true;
            tilt_.moving = old.moving;
            tilt_.hold_x = tilt_.hold_y = tilt_.last_x = tilt_.last_y = .025f;
            return Cover(base, drawn);
        }
        const float dt = static_cast<float>(time - old.time) * 1.e-9f;
        const auto change = core::Multiply(core::Conjugate(old.pose), orientation);
        const float sine = std::sqrt(change.x*change.x + change.y*change.y + change.z*change.z);
        const auto angle = 2 * std::atan2(sine, std::abs(change.w));
        if (!(angle < .35f)) return drawn;
        tilt_.moving = angle > kTurning * dt ? time : old.moving;

        const auto need = [&](float radians, float& x_guard, float& y_guard, float limit = .061086524f) {
            const float half = .5f * std::min(limit, radians + .003f);
            const float s = std::sin(half) / sine;
            const core::Quat range{change.x*s, change.y*s, change.z*s, std::cos(half)};
            for (const auto& f : base.fields) {
                for (auto turn : {range, core::Conjugate(range)}) {
                    for (auto u : {f.left, f.right}) for (auto v : {f.down, f.up}) {
                        const auto p = core::Rotate(turn, {u, v, -1});
                        if (!(p.z < -.2f)) return false;
                        x_guard = std::max(x_guard, p.x / (-p.z * (p.x < 0 ? f.left : f.right)));
                        y_guard = std::max(y_guard, p.y / (-p.z * (p.y < 0 ? f.down : f.up)));
                    }
                }
            }
            return true;
        };
        float x_guard = 1, y_guard = 1, late_x = 1, late_y = 1;
        if (2 * std::hypot(change.x, change.z) > kTurning * dt &&
            !need(angle / (45 * dt), x_guard, y_guard)) return drawn;
        // Keep independent holds. Alternating fresh and previously released
        // views must never shorten the original guard on a turn reversal.
        tilt_.age_hold = span > 1.f/45 + .00001f && span >= old.span ? .045f : std::max(0.f, old.age_hold - dt);
        tilt_.span = tilt_.age_hold ? std::max(span, old.span) : span;
        if (angle > kTurning * dt && tilt_.age_hold &&
            !need(angle * tilt_.span / dt, late_x, late_y)) return drawn;
        // Keep both optical centres and a common grid. At saturation spend
        // only the remaining room, never trim the yaw coverage.
        const auto update = [&](float last, float target, float& hold) {
            hold = target >= last && target > 1 ? (generated ? kGeneratedHold : kHold) : std::max(0.f, hold - dt);
            if (target > last) return std::min({1.14999f, target, last + dt * 1.65f});
            return hold ? last : std::max(target, last - dt * .55f);
        };
        tilt_.hold_x = old.hold_x;
        tilt_.hold_y = old.hold_y;
        tilt_.x = update(old.x, x_guard, tilt_.hold_x);
        tilt_.y = update(old.y, y_guard, tilt_.hold_y);
        tilt_.last_x = old.last_x;
        tilt_.last_y = old.last_y;
        tilt_.late_x = update(old.late_x, late_x, tilt_.last_x);
        tilt_.late_y = update(old.late_y, late_y, tilt_.last_y);
        // The current angular step can need support before the smoothed guard reaches its target.
        // Advance only the part already requested by actual movement. Keep the previous hold
        // intact on reversal, the same optical centres, and the full common field of both eyes.
        const auto target_x = std::max(x_guard, late_x);
        const auto target_y = std::max(y_guard, late_y);
        const bool vertical = target_y > target_x;
        const auto advance = [&](float normal, float previous, float need, float extra) {
            const auto limit = std::min(1.14999f, normal * (1.f + extra));
            const auto goal = std::min(need, limit);
            const auto fast = std::min(goal, previous + dt * 3.85f);
            return std::max(normal, std::min(limit, std::max(fast, previous - dt * .75f)));
        };
        tilt_.start_x = advance(std::max(tilt_.x, tilt_.late_x), old.start_x, target_x, vertical ? .018f : .041f);
        tilt_.start_y = advance(std::max(tilt_.y, tilt_.late_y), old.start_y, target_y, vertical ? .041f : .018f);
        // The original guard is a floor, including the hold through a reversal.
        // When the third tick was actually observed, use at most one more percent
        // of either axis for the part of a 3.7 degree turn that will still fit.
        float third_x = 1, third_y = 1;
        if (tilt_.age_hold && angle * tilt_.span > .058086524f * dt &&
            !need(angle * tilt_.span / dt, third_x, third_y, .064577183f)) return drawn;
        const auto extend = [&](float previous, float target, float base_guard) {
            const float ramp = std::clamp(target, previous - dt * .75f, previous + dt * 3.85f);
            return std::min({ramp, base_guard * 1.01f, 1.14999f});
        };
        tilt_.third_x = extend(old.third_x, third_x, tilt_.start_x);
        tilt_.third_y = extend(old.third_y, third_y, tilt_.start_y);
        // A slow turn on the board can still show a named view four pulses old.
        // Protect only an observed interval. Never extend across a missed pose.
        // Both observations must name exactly the same source time. An isolated
        // old age or a doubled interval between poses cannot renew this support.
        tilt_.age = age_ns > 0 && age_ns <= 55'000'000 ? age_ns : 0;
        const bool measured = tilt_.age > 34'000'000 && old.age && time - old.time <= 20'000'000 &&
                              tilt_.age - old.age == time - old.time;
        // A late pair can recur after several on-time pairs on a moving board.
        // Keep the observed interval only. It adds nothing at rest or after a gap.
        tilt_.four_hold = measured ? .17f : std::max(0.f, old.four_hold - dt);
        tilt_.four_span = measured ? std::min(static_cast<float>(age_ns) * 1.e-9f, 4.f / 90)
                                   : tilt_.four_hold ? old.four_span : 0;
        float four_x = 1, four_y = 1;
        if (tilt_.four_hold && angle > kTurning * dt &&
            !need(angle * tilt_.four_span / dt, four_x, four_y, .064577183f)) return Cover(base, drawn);
        const auto fourth = [&](float previous, float target, float normal, float limit) {
            const float ramp = std::clamp(target, previous - dt * .75f, previous + dt * 3.85f);
            return std::min({ramp, normal * limit, 1.14999f});
        };
        const bool upright = four_y > four_x;
        tilt_.four_x = fourth(old.four_x, four_x, std::max(tilt_.start_x, tilt_.third_x), upright ? 1.019f : 1.032f);
        tilt_.four_y = fourth(old.four_y, four_y, std::max(tilt_.start_y, tilt_.third_y), upright ? 1.032f : 1.019f);
        return Cover(base, drawn);
    }

private:
    EyeLens Cover(const EyeLens& base, EyeLens drawn) const {
        const float cover_x = std::max({tilt_.x, tilt_.late_x, tilt_.start_x, tilt_.third_x, tilt_.four_x});
        const float cover_y = std::max({tilt_.y, tilt_.late_y, tilt_.start_y, tilt_.third_y, tilt_.four_y});
        float gain_x = 1, gain_y = 1;
        for (int i=0; i<2; ++i) {
            const auto &f=drawn.fields[i], &a=base.fields[i];
            gain_x=std::max(gain_x,(f.right-f.left)/(a.right-a.left));
            gain_y=std::max(gain_y,(f.up-f.down)/(a.up-a.down));
        }
        if (gain_x < cover_x) for (auto& f : drawn.fields) {
            f.left *= cover_x/gain_x;
            f.right *= cover_x/gain_x;
        }
        if (gain_y < cover_y) for (auto& f : drawn.fields) {
            f.down *= cover_y/gain_y;
            f.up *= cover_y/gain_y;
        }
        return drawn;
    }

public:
    EyeLens For(const EyeLens& base, core::Vec3 forward, std::int64_t display_ns, bool tracked) {
        if (!tracked || !(std::hypot(forward.x, forward.z) > .45f) || display_ns <= 0) {
            *this = {};
            return base;
        }
        if (display_ns <= last_ || !last_ || display_ns - last_ > 55'000'000) {
            // A missed display interval invalidates the velocity measurement.
            // Keep only the last angular coverage, and only briefly. The incoming
            // eye poses are still the real ones. Repeated gaps cannot renew it.
            const auto keep = display_ns > last_ && turning_at_ && display_ns - turning_at_ <= 170'000'000;
            const float recent = keep ? margin_ : 0;
            const auto real_turn = keep ? turning_at_ : 0;
            *this = {};
            margin_ = recent;
            turning_at_ = real_turn;
            last_ = display_ns;
            previous_ = forward;
            return Apply(base, margin_);
        }
        const float dt = static_cast<float>(display_ns - last_) * 1e-9f;
        const float step = std::abs(std::atan2(forward.x * previous_.z - forward.z * previous_.x,
                                               forward.x * previous_.x + forward.z * previous_.z));
        last_ = display_ns;
        previous_ = forward;
        if (!(step <= .35f)) {
            *this = {};
            return base;
        }
        // One 45 Hz pair of coverage, capped at 3.5 degrees. Ignore fine tremor.
        // Grow over several display frames and return gently after a short hold.
        const float speed = step / dt;
        const float target = speed > kTurning ? std::min(.061086524f, speed / 45 + .003f) : 0;
        if (target > 0) turning_at_ = display_ns;
        if (target >= margin_ && target > 0) hold_ = .07f;
        else hold_ = std::max(0.f, hold_ - dt);
        if (target > margin_) margin_ = std::min(target, margin_ + dt * .74f);
        else if (!hold_) margin_ = std::max(target, margin_ - dt * .26f);
        return Apply(base, margin_);
    }

private:
    static EyeLens Apply(const EyeLens& lens, float radians) {
        if (!(radians > 0)) return lens;
        for (const auto& f : lens.fields) {
            if (!(f.left > -3 && f.left < 0 && f.right > 0 && f.right < 3 &&
                  f.up > 0 && f.down < 0 && std::isfinite(f.up - f.down))) return lens;
        }
        EyeLens result = lens;
        if (Widen(lens, radians, result)) return result;

        // A valid margin stays valid at every smaller angle. Keep as much
        // coverage as both eyes can draw within the same budget.
        float lower = 0, upper = radians;
        for (int i = 0; i < 12; ++i) {
            const float angle = (lower + upper) * .5f;
            if (Widen(lens, angle, result)) lower = angle;
            else upper = angle;
        }
        return result;
    }

    static bool Widen(const EyeLens& lens, float radians, EyeLens& result) {
        constexpr float budget = 1.15f;
        const float outer = std::max({-lens.fields[0].left, -lens.fields[1].left, lens.fields[0].right, lens.fields[1].right});
        const float z = std::cos(radians) - outer * std::sin(radians);
        if (!(z >= 1.f / budget)) return false;
        EyeLens candidate = lens;
        for (auto& f : candidate.fields) {
            const float width = f.right - f.left;
            const float left = std::tan(std::atan(f.left) - radians);
            const float right = std::tan(std::atan(f.right) + radians);
            if (!(right - left <= budget * width)) return false;

            // On asymmetric lenses, adding the same angle to both edges moves the
            // forward ray between pixels. It can even step the left cloud band by
            // a texel. Keep its fraction of the tile fixed while covering both rays.
            // At the limit spend only the spare width on the less demanding side.
            const float spare = std::max(0.f, 1.149999f * width - (right - left));
            if (left / f.left >= right / f.right) {
                f.right = std::clamp(f.right * (left / f.left), right, right + spare);
                f.left = left;
            } else {
                f.left = std::clamp(f.left * (right / f.right), left - spare, left);
                f.right = right;
            }
            // An outer ray under yaw reaches farther vertically after dividing by depth.
            f.up /= z;
            f.down /= z;
        }
        result = candidate;
        return true;
    }
    struct Tilt {
        std::int64_t time = 0;
        core::Quat pose{};
        float x = 1, y = 1, hold_x = 0, hold_y = 0;
        float late_x = 1, late_y = 1, last_x = 0, last_y = 0;
        float start_x = 1, start_y = 1, third_x = 1, third_y = 1;
        float age_hold = 0, span = 0;
        float four_x = 1, four_y = 1, four_hold = 0, four_span = 0;
        std::int64_t moving = 0, age = 0;
        bool interrupted = false;
    } tilt_;
    std::int64_t last_ = 0, turning_at_ = 0;
    core::Vec3 previous_{};
    float margin_ = 0, hold_ = 0;
};

}  // namespace ds2
