// The label on a box that he holds before his eyes (issue 140): when it shows, and where on the box it lies. It only shows. No
// gesture ends or begins with it.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>

#include "core/hand_grab.h"
#include "core/panel_place.h"
#include "core/pose.h"

namespace core {

// The point of the box's surface between its middle and the eyes. The eyes and the box in the same space.
inline std::optional<Vec3> FaceToward(const CargoBox& box, Vec3 eyes) {
    const auto half = (box.high - box.low) * .5f, inside = (box.low + box.high) * .5f;
    const auto middle = box.at + box.right * inside.x + box.forward * inside.y + box.up * inside.z;
    const auto to = eyes - middle;
    const float distance = Length(to);
    if (!(distance > .01f)) return {};
    const auto way = to * (1 / distance);
    float out = std::numeric_limits<float>::infinity();
    const auto face = [&](Vec3 axis, float reach) {
        const float along = std::abs(Dot(way, axis));
        if (along > .001f) out = std::min(out, reach / along);
    };
    face(box.right, half.x);
    face(box.forward, half.y);
    face(box.up, half.z);
    if (!(out >= 0 && out < distance)) return {};  // the eyes are in the box, or it has no size
    return middle + way * out;
}

// A small card on that point, turned to the eyes and level from side to side. As far away as the hand holds the box it takes about
// as much of the view as the names over the structures. Nothing with the box at the nose, where no eye reads.
inline std::optional<PanelPlane> LabelOnBox(const Pose& head, Vec3 face, float aspect) {
    constexpr float kNearest = .15f, kOff = .01f;  // kOff: before the face, so it does not sink into a bent one
    const auto back = head.position - face;
    const float distance = Length(back);
    auto side = Rotate(head.orientation, {1, 0, 0});
    side.y = 0;  // a head on its side does not tip it, and one that looks straight down still has a right
    const float level = Length(side);
    if (!(distance >= kNearest && distance <= 1 && level >= .3f && aspect > 0)) return {};
    const auto x = side * (1 / level);
    const auto up = Cross(back * (1 / distance), x);
    const float tall = Length(up);
    if (!(tall >= .3f)) return {};
    const auto y = up * (1 / tall), z = Cross(x, y);
    const float width = std::clamp(distance * .42f, .09f, .17f);
    return PanelPlane{{FromAxes(x, y, z), face + z * kOff}, width, width / aspect};
}

// He looks at the box, near and at rest, for half a second. The label goes as soon as one of these ends, with wider limits than
// those that brought it, so it does not flicker at the edge of one.
//
//   - A large box at the chest is within reach of the eyes the whole time. So it is not enough that a box is near.
//   - The place of the box comes 30 times a second and the head's more often. The speed is that of an eased point behind it: at
//     `kSlow` metres of lag the box goes at 0.17 m/s, at `kFast` at 0.4.
class CargoLabel {
public:
    static constexpr std::uint64_t kLookMs = 500, kGapMs = 250;
    static constexpr float kNear = .45f, kFar = .52f;        // metres, from the eyes to the face of the box
    static constexpr float kLooks = 30, kLooksAway = 40;     // degrees from the middle of the view
    static constexpr float kSlow = .025f, kFast = .06f, kEaseMs = 150;

    // Once per frame. `face` is that point in the space of the head, or nothing without a box in a hand. `calm` is that nothing is
    // about to happen to the box: no opening hand, no limb or back that it would stay on.
    bool Follow(std::uint64_t now, const Pose& head, std::optional<Vec3> face, bool calm) {
        const auto away = face ? *face - head.position : Vec3{};
        const float distance = Length(away);
        if (!face || !calm || !std::isfinite(distance) || now < last_ || (since_ && now - last_ > kGapMs)) {
            *this = {};
            last_ = now;
            return false;
        }
        const float part = since_ ? 1 - std::exp(-static_cast<float>(now - last_) / kEaseMs) : 1.f;
        last_ = now;
        if (!since_) since_ = now;
        eased_ = eased_ + (away - eased_) * part;
        const float lag = Length(away - eased_);
        const float ahead = Dot(away, Rotate(head.orientation, {0, 0, -1}));
        const auto within = [&](float degrees) { return ahead >= distance * std::cos(degrees * std::numbers::pi_v<float> / 180); };
        const bool stays = shown_ ? distance <= kFar && within(kLooksAway) && lag <= kFast
                                  : distance <= kNear && within(kLooks) && lag <= kSlow;
        if (!stays) since_ = now;
        shown_ = stays && (shown_ || now - *since_ >= kLookMs);
        return shown_;
    }
    bool shown() const { return shown_; }

private:
    std::optional<std::uint64_t> since_;  // near, looked at and at rest since then
    std::uint64_t last_ = 0;
    Vec3 eased_{};
    bool shown_ = false;
};

}  // namespace core
