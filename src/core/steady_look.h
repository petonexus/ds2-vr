// The calm camera of a recording. A picture is drawn where the head was guessed to be, through a lens that opens in a turn. The
// headset undoes both and a recording of the plain picture does not: the guess shakes, and the lens makes the world shrink and
// grow. Here every picture is seen from where the head really was, lightly smoothed, and always through the same lens.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <optional>

#include "core/pose.h"
#include "core/projection.h"

namespace core {

struct DrawnLook {
    Quat look;
    Frustum field;
};

// The fixed lens of a recording, in the tangents of the eye's own field. It stays `margin` degrees inside the sides that every
// picture has: that much a picture can be turned with no side of it in view. The horizon stands a little above the middle.
inline std::optional<Frustum> RecordLens(const Frustum& eye, float shape = 16.f / 9, float margin = 6) {
    const float inside = margin * (std::numbers::pi_v<float> / 180);
    const auto closer = [&](float side) { return std::tan(std::atan(side) - std::copysign(inside, side)); };
    const Frustum most{closer(eye.left), closer(eye.right), closer(eye.down), closer(eye.up)};
    if (!(most.left < 0 && most.right > 0 && most.down < 0 && most.up > 0 && most.right - most.left < 20 && shape > 0)) return {};
    const float height = std::min((most.right - most.left) / shape, most.up - most.down), width = height * shape;
    const float middle = (most.left + most.right) / 2, up = std::clamp(.42f * height, height + most.down, most.up);
    return Frustum{middle - width / 2, middle + width / 2, up - height, up};
}

// Whether the whole view of `lens` from `look` lies inside the picture. A straight side stays straight, so the corners say it.
inline bool Covers(const DrawnLook& drawn, Quat look, const Frustum& lens) {
    const auto turn = Multiply(Conjugate(drawn.look), look);
    constexpr float kTolerance = 1e-4f;
    for (const float x : {lens.left, lens.right}) {
        for (const float y : {lens.down, lens.up}) {
            const auto ray = Rotate(turn, {x, y, -1});
            if (!(ray.z < -.1f)) return false;
            const float across = ray.x / -ray.z, high = ray.y / -ray.z;
            if (!(across > drawn.field.left - kTolerance && across < drawn.field.right + kTolerance &&
                  high > drawn.field.down - kTolerance && high < drawn.field.up + kTolerance)) return false;
        }
    }
    return true;
}

// Three rows for (u, v, 1), a place in the recording from its top left corner. They give the place in the picture, as x, y and
// what to divide both by.
using PictureMap = std::array<std::array<float, 4>, 3>;

inline PictureMap MapInto(const DrawnLook& drawn, Quat look, const Frustum& lens) {
    const auto turn = Multiply(Conjugate(drawn.look), look);
    const std::array<Vec3, 3> parts{Rotate(turn, {lens.right - lens.left, 0, 0}), Rotate(turn, {0, lens.down - lens.up, 0}),
                                    Rotate(turn, {lens.left, lens.up, -1})};
    const auto& f = drawn.field;
    PictureMap map{};
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto& p = parts[i];
        map[0][i] = (p.x + f.left * p.z) / (f.right - f.left);
        map[1][i] = (-f.up * p.z - p.y) / (f.up - f.down);
        map[2][i] = -p.z;
    }
    return map;
}

// The whole of a flat picture of this shape, with black beside it where the window has another one.
inline PictureMap MapWhole(float picture, float window) {
    const float wide = std::max(window / picture, 1.f), high = std::max(picture / window, 1.f);
    return {{{wide, 0, (1 - wide) / 2, 0}, {0, high, (1 - high) / 2, 0}, {0, 0, 1, 0}}};
}

// Where the recording looks. One thread. Times are in seconds.
class SteadyLook {
public:
    // Where the head was at `time` by the headset's clock. `arrived` is the clock that At is asked with.
    void Follow(Quat look, double time, double arrived, std::uint64_t epoch) {
        const auto& last = path_[newest_];
        if (count_ && (epoch != epoch_ || !(time > last.time) || time - last.time > kPause)) count_ = 0;
        const double ahead = time - arrived;
        ahead_ = count_ ? ahead_ + (ahead - ahead_) / 32 : ahead;  // loops arrive unevenly, their times do not
        epoch_ = epoch;
        newest_ = (newest_ + 1) % path_.size();
        path_[newest_] = {time, look};
        count_ = std::min(count_ + 1, path_.size());
    }

    // The look for a picture that is shown now. It always lies where the picture covers the lens.
    Quat At(double now, const DrawnLook& drawn, const Frustum& lens) {
        const double passed = now - last_;
        last_ = now;
        if (count_ < 2) return Restart(drawn.look);
        const auto head = Head(now + ahead_ - kDelay);
        if (!going_ || !(passed > 0 && passed < kPause) || Apart(drawn.look, head) > kFar) {
            // A cut, such as a snap turn on its way: the picture as it was drawn, until the two agree again.
            const bool near_enough = Covers(drawn, head, lens);
            Restart(near_enough ? head : drawn.look);
            going_ = near_enough;
            return look_;
        }
        const auto dt = static_cast<float>(passed);
        speed_ += (Apart(before_, head) / dt - speed_) * Part(kSpeedHz, dt);
        before_ = head;
        look_ = Between(look_, head, Part(kCalmHz + kHzPerDegree * speed_, dt));
        if (Covers(drawn, look_, lens)) return look_;
        ++pulled_;
        if (!Covers(drawn, drawn.look, lens)) return Restart(drawn.look);
        float most = 0, least = 1;  // of the way from the drawn look, which always fits, to the wanted one, which does not
        for (int i = 0; i < 12; ++i) {
            const float middle = (most + least) / 2;
            (Covers(drawn, Between(drawn.look, look_, middle), lens) ? most : least) = middle;
        }
        return look_ = Between(drawn.look, look_, most);
    }

    std::uint64_t pulled() const { return pulled_; }  // how often the picture's side was in the way

    // Degrees between two looks.
    static float Apart(Quat a, Quat b) {
        const auto turn = Multiply(Conjugate(a), b);
        return 2 * std::atan2(Length({turn.x, turn.y, turn.z}), std::abs(turn.w)) * (180 / std::numbers::pi_v<float>);
    }

private:
    // Chosen on the head of his session of 22 December, six stretches of 20 seconds. The head turned back in 1.8 % of its steps,
    // the drawn camera in 17 %, and this in 0.6 %. The picture's side was in the way in 1.7 % of the frames, with no wider lens
    // counted. Slow turns are held back by some 0.7 degrees, fast ones by 2.
    static constexpr double kDelay = .03;       // behind the time that the headset draws for: the head's path is known until there
    static constexpr float kCalmHz = 1, kHzPerDegree = .08f, kSpeedHz = 1.5f;
    static constexpr double kPause = .2;
    static constexpr float kFar = 25;  // degrees: no head leaves a picture that far behind

    struct Sample {
        double time = 0;
        Quat look;
    };

    static float Part(float hz, float dt) { return 1 - std::exp(-2 * std::numbers::pi_v<float> * hz * dt); }

    Quat Restart(Quat look) {
        look_ = before_ = look;
        speed_ = 0;
        going_ = count_ >= 2;
        return look_;
    }

    Quat Head(double time) const {
        const Sample* later = &path_[newest_];
        for (std::size_t i = 1; i < count_; ++i) {
            const auto& earlier = path_[(newest_ + path_.size() - i) % path_.size()];
            if (earlier.time <= time) {
                const double part = std::min((time - earlier.time) / (later->time - earlier.time), 1.);
                return Between(earlier.look, later->look, static_cast<float>(part));
            }
            later = &earlier;
        }
        return later->look;
    }

    std::array<Sample, 16> path_{};
    std::size_t newest_ = 0, count_ = 0;
    std::uint64_t epoch_ = 0, pulled_ = 0;
    double ahead_ = 0, last_ = 0;
    Quat look_, before_;
    float speed_ = 0;
    bool going_ = false;
};

}  // namespace core
