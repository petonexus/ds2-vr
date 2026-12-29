#include "ds2/drawn_body.h"

namespace ds2 {

std::optional<core::PalmNow> DrawnPalm(const decima::ArmPoseSample& native, const RetargetedArm& arm, std::size_t side, core::Vec3 at) {
    const auto& glove = native.hands[side];
    if (!glove) return {};
    const auto unit = [](core::Vec3 v) { return v * (1 / core::Length(v)); };
    const auto fingers = glove->middle - native.joints[3 * side + 2].model;
    if (!(core::Length(fingers) > .001f)) return {};
    const auto along = unit(fingers);
    const auto across = glove->index - glove->little;
    const auto thumb = across - along * core::Dot(across, along);
    if (!(core::Length(thumb) > .001f)) return {};
    const auto turned = [&](core::Vec3 v) { return core::Rotate(arm.ik.hand.rotation, v); };
    const auto facing = core::Cross(along, unit(thumb)) * (side == 0 ? 1.f : -1.f);
    return core::PalmNow{at, turned(along), turned(unit(thumb)), turned(facing)};
}

core::Limbs DrawnLimbs(const RetargetedArms& arms, core::Vec3 right) {
    core::Limbs limbs;
    for (std::size_t side = 0; side < 2; ++side) {
        const auto outward = right * (side == 0 ? -1.f : 1.f);
        if (arms[side]) limbs[side] = core::LimbNow{arms[side]->ik.solved_shoulder, arms[side]->ik.solved_elbow, outward};
    }
    return limbs;
}

}  // namespace ds2
