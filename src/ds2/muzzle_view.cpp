#include "ds2/muzzle_view.h"

#include <cmath>

#include "core/gun_feel.h"

namespace ds2 {
namespace {
bool Aimed(std::uint64_t now, const GunGrip& hand) {
    const auto q = hand.model.orientation, c = hand.controller;
    return hand.tick && hand.tick <= now && now - hand.tick <= core::kGunHandFreshMs && hand.gun.weapon && hand.gun.id &&
           core::GunAimed(hand.gun.state) &&
           std::abs(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w - 1) < .001f &&
           std::abs(c.x * c.x + c.y * c.y + c.z * c.z + c.w * c.w - 1) < .001f &&
           std::isfinite(core::Length(hand.model.position));
}
}  // namespace

bool MuzzleView::Observe(std::uint64_t now, std::uintptr_t player, const GunGrip& hand, const decima::BodyFrame& body,
                         const decima::BodyFrame& muzzle) {
    *this = {};
    if (!player || !Aimed(now, hand)) return false;
    // The headset draws from the raw controller, while two hands steer the wrist the game's barrel follows. Express the barrel in
    // the controller's axes so that the marker lands on it either way.
    const auto inverse = core::Conjugate(hand.controller);
    // Take the difference of the two double world positions before conversion to float.
    const auto origin = core::Rotate(inverse, body.Point(muzzle.position) - hand.model.position);
    const auto forward = core::Rotate(inverse, body.Direction(muzzle.forward));
    // A source metres away from the hand, or pointing backwards, belongs to another pose.
    if (!(core::Length(origin) < 2 && std::abs(core::Length(forward) - 1) < .003f && core::PointsAhead(forward))) return false;
    player_ = player;
    weapon_ = hand.gun.weapon;
    sample_ = {hand.tick, now, hand.gun.id, hand.supported, {origin, forward}};
    return true;
}

std::optional<MuzzleReading> MuzzleView::Read(std::uint64_t now, std::uintptr_t player, const GunGrip& hand,
                                             std::uint16_t xr_weapon) const {
    if (!player || player != player_ || !Aimed(now, hand) || weapon_ != hand.gun.weapon || sample_.id != hand.gun.id ||
        sample_.id != xr_weapon || sample_.supported != hand.supported || hand.tick < sample_.input ||
        now < sample_.sampled || now - sample_.input > core::kGunHandFreshMs) return {};
    auto current = sample_;
    current.used = now;
    return current;
}

}  // namespace ds2
