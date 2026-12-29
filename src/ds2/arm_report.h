// The text of `arms`: a model sample, a trial frame and the player's hands, for whoever reads the probe.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "decima/arm_pose.h"
#include "decima/hand_state.h"
#include "ds2/arm_sample_trial.h"

namespace decima { struct MechanicsOffers; }

namespace ds2 {

struct Observation {
    std::uint64_t tick;
    decima::ArmPoseSample pose;
    std::optional<ArmAnchor> eyes{};  // the resting eyes that it was posed for
};
struct NativeSupportHand {
    std::uint64_t tick;
    decima::HandState hands;
    bool preserved;
    unsigned weapon_state;
};

std::string Describe(const std::optional<Observation>& observation);
std::string DescribeTrialFrame(const std::optional<ArmTrialFrame>& sample);
std::string Describe(const std::optional<decima::HandState>& held, bool board);
std::string Describe(const std::optional<SupportTransition>& event);
std::string Describe(const std::optional<NativeSupportHand>& sample);

struct FightingReport;
struct EscapeChoices;
std::string DescribeMelee(const FightingReport& melee, const EscapeChoices& choices);
std::string DescribeOffers(const decima::MechanicsOffers& state, std::uintptr_t base, const std::string& ride);

}  // namespace ds2
