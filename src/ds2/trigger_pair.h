// Two observations of the same skeleton evaluation, before and after applying the controller pose.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "decima/arm_pose.h"
#include "decima/gun_aim.h"

namespace ds2 {
struct TriggerInput {
    std::uint64_t tick, input_tick;
    std::uintptr_t player;
    decima::Gun gun;
    bool long_gun, supported;
    float input, visual, own;
};

struct IndexPose {
    core::Vec3 wrist;
    decima::ArmPoseSample::Hand hand;
};

struct IndexChange {
    IndexPose native, written;
};

struct TriggerPair {
    TriggerInput source;
    IndexChange right;
    std::optional<IndexChange> left;
    bool Current(std::uint64_t now, std::uintptr_t player, decima::Gun gun) const;
    std::string Json() const;
};

std::optional<TriggerPair> ReadTriggerPair(TriggerInput source, const decima::ArmPoseSample& before,
                                            const decima::ArmPoseSample& after);
}  // namespace ds2
