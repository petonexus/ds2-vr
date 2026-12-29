#include "ds2/support_hold.h"

#include <cmath>

#include "core/json.h"
#include "core/support_grip.h"
#include "decima/gun_holds.h"
#include "ds2/arm_retarget.h"

namespace ds2 {
namespace {

std::optional<core::Pose> GripOf(const decima::ArmPoseSample& native, std::size_t side) noexcept {
    const auto& hand = native.hands[side];
    if (!hand) return {};
    const auto wrist = native.joints[side * 3 + 2].model;
    auto fingers = hand->middle - wrist, thumb = hand->index - hand->little;
    const float reach = core::Length(fingers);
    if (!(reach > .02f)) return {};
    fingers = fingers * (1 / reach);
    thumb = thumb - fingers * core::Dot(thumb, fingers);
    const float across = core::Length(thumb);
    if (!(across > .01f)) return {};
    thumb = thumb * (1 / across);
    const auto x = core::Cross(fingers, thumb);
    const auto facing = side == 0 ? x : x * -1;
    return core::Pose{core::FromAxes(x, fingers * -1, thumb * -1), wrist + fingers * kPalmAlong + facing * kPalmOff};
}

}  // namespace

std::optional<core::Pose> HoldOf(const decima::ArmPoseSample& native) noexcept {
    const auto left = GripOf(native, 0), right = GripOf(native, 1);
    if (!left || !right) return {};
    const auto back = core::Conjugate(right->orientation);
    const auto apart = left->position - right->position;
    const float length = core::Length(apart);
    const auto place = core::Rotate(back, apart);
    // The second handle of a heavy machine gun is farther away than any fore-end.
    if (!(length > .1f && length < (core::BarrelTowards(place).z < 0 ? .95f : .75f))) return {};
    return core::Pose{core::Multiply(back, left->orientation), place};
}

std::optional<core::Pose> ModelHold(std::uint16_t gun) noexcept {
    const auto mark = decima::LeftHandMark(gun);
    if (!mark) return {};
    // From the axes of the gun to those of the right grip, and from the mark to the palm. Fitted to what the game showed with a
    // rifle, two shotguns and a light machine gun (guns 19, 34, 37 and 47): each axis is off by at most 4 cm.
    const core::Vec3 palm{mark->at.x - .01f, -mark->at.y - .08f, -mark->at.z + .015f};
    if (mark->handle == decima::GunHandle::Pistol) return core::SupportGrip({}, false);
    // Around an upright handle from its side. Under a fore-end as the game holds those four, on average.
    if (mark->handle == decima::GunHandle::Upright) return core::Pose{{}, palm};
    return core::Pose{{-.2461f, .5780f, .1683f, .7596f}, palm};
}

std::string HoldText(const std::optional<SupportPlace>& place) {
    if (!place) return "null";
    const auto& [q, p] = place->left;
    return core::Json().Add("gun", place->gun).Add("x", p.x).Add("y", p.y).Add("z", p.z)
        .Add("qx", q.x).Add("qy", q.y).Add("qz", q.z).Add("qw", q.w).Text();
}

void SupportHolds::See(std::uint16_t gun, bool aiming, const decima::ArmPoseSample& native, std::uint64_t now) {
    constexpr std::uint64_t kRestMs = 100;
    constexpr float kStill = .004f, kTurned = .9998f;  // metres, and the cosine of half of 2.3 degrees
    const auto hold = gun && aiming ? HoldOf(native) : std::nullopt;
    if (!hold) {
        rest_.reset();
        return;
    }
    const auto same = [&](const core::Pose& a) {
        const auto &p = a.orientation, &q = hold->orientation;
        return core::Length(a.position - hold->position) < kStill && std::abs(p.x * q.x + p.y * q.y + p.z * q.z + p.w * q.w) > kTurned;
    };
    if (!rest_ || rest_->place.gun != gun || now < rest_->since || !same(rest_->place.left)) rest_ = Rest{{gun, *hold}, now};
    else if (now - rest_->since >= kRestMs) places_[gun] = *hold;
}

std::optional<core::Pose> SupportHolds::Of(std::uint16_t gun) const {
    const auto place = places_.find(gun);
    return place == places_.end() ? std::nullopt : std::optional(place->second);
}

}  // namespace ds2
