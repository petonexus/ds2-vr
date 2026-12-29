// The player's hands on a ladder. The session says which rung or rail each closed hand holds, and the glove is drawn there, in
// the very evaluation that poses the arms, for as long as the hand holds it and wherever the player climbs meanwhile.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "core/json.h"
#include "core/ladder_hold.h"
#include "decima/ladder_place.h"
#include "ds2/arm_sample_trial.h"
#include "ds2/arm_torso.h"
#include "ds2/bar_hands.h"

namespace ds2 {

// The ladder of the local player, whose action `held` says. Any thread may ask, also without it.
std::optional<decima::LadderPlace> PlayersLadder(std::uintptr_t player, const std::optional<decima::HandState>& held) noexcept;
std::optional<decima::LadderPlace> PlayersLadder(std::uintptr_t player) noexcept;

class LadderHands {
public:
    // `body` is the player's root, by which this evaluation is drawn.
    void Follow(const std::optional<decima::LadderPlace>& ladder, const ArmAnchor& anchor,
                const std::optional<decima::BodyFrame>& body, const ArmSampleTrial& trial, std::uint64_t now) noexcept;
    const Handles& handles() const { return handles_; }
    const std::optional<core::LadderSpot>& spot() const { return spot_; }
    // For the reply to an arms sample: the ladder, and where it is before the player's hands while that is known.
    void Say(core::Json& controls, std::uint64_t now) const;
    // For whoever looks on: the ladder, what each hand holds, and how far the arm of `trial` falls short of it.
    std::string Report(const ArmSampleTrial& trial, std::uint64_t now) const;

private:
    std::optional<core::LadderSpot> spot_;
    std::uint64_t at_ = 0;
    int stands_ = 0;
    core::LadderHolds holds_{};
    std::array<std::uint64_t, 2> held_{};
    Handles handles_{};
};

}  // namespace ds2
