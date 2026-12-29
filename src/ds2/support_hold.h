// Where the left hand holds each long gun. The game puts both hands on a gun it aims, every gun at a place of its own, and the
// player's left hand goes to that same place. Until the game has aimed a gun, the mark in its model stands in, and for a gun
// without one the general place of core::SupportGrip.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>

#include "decima/arm_pose.h"

namespace ds2 {

// The left grip in the axes of the right one, as two controllers would give the hands of this native pose. The inverse of
// what ReachGrips does with each of them. Nothing without the fingers of both hands, or with the hands apart or in one place.
std::optional<core::Pose> HoldOf(const decima::ArmPoseSample& native) noexcept;

// Where the model of a gun marks the left hand, as the game's own animation holds it to within 4 cm. For a gun that the game has
// not aimed yet. Nothing for a gun that no hand of the player ever holds in front.
std::optional<core::Pose> ModelHold(std::uint16_t gun) noexcept;

struct SupportPlace {
    std::uint16_t gun;
    core::Pose left;  // in the axes of the right grip
};
std::string HoldText(const std::optional<SupportPlace>& place);

class SupportHolds {
public:
    // Each native pose with this gun out. `aiming` says that the game aims it with both hands free. The hands are still on
    // their way to the gun when the aim starts, so a place counts once they have rested on it.
    void See(std::uint16_t gun, bool aiming, const decima::ArmPoseSample& native, std::uint64_t now);
    std::optional<core::Pose> Of(std::uint16_t gun) const;

private:
    struct Rest { SupportPlace place; std::uint64_t since; };
    std::optional<Rest> rest_;
    std::map<std::uint16_t, core::Pose> places_;
};

}  // namespace ds2
