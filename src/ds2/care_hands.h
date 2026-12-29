// Both hands on the pod while the player rocks it (core/pod_hold.h). The gloves lie on it as the game's own hands do, with their
// fingers, and the pod is where the gloves are.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "core/hand_curl.h"
#include "core/pod_hold.h"
#include "decima/arm_pose.h"
#include "decima/care_pod.h"
#include "decima/hand_state.h"
#include "ds2/arm_retarget.h"
#include "ds2/bar_hands.h"

namespace ds2 {

class CareHands {
public:
    // One evaluation of the arms after another, before the mod poses them: `model` stands as the animation has it. `grips` are the
    // controllers in the frame of `anchor`.
    void Follow(std::uintptr_t player, std::uintptr_t model, const std::optional<decima::HandState>& held, const decima::ArmPoseSample& pose,
                const ArmAnchor& anchor, const decima::BodyFrame& body, const GripPoses& grips, const std::array<core::HandCurl, 2>& curls,
                std::uint64_t now) noexcept;
    // And after it: puts the pod into the gloves, or back to where the game has it.
    void Place(std::uintptr_t model) noexcept;
    // The mod leaves the arms alone. On any thread, so it touches nothing of the game: Settle gives the pod back.
    void Drop() noexcept;
    bool left() const { return loan_.left(); }
    // After an evaluation of the player's model that follows a Drop, on its thread.
    void Settle(std::uintptr_t player) noexcept;
    bool holds() const { return hold_.holds(); }
    const Handles& handles() const { return handles_; }  // where the controllers would be for these gloves

private:
    std::optional<decima::PodHang> Hang() noexcept;  // of now

    core::PodHold hold_;
    Handles handles_{};
    std::uintptr_t player_ = 0;
    core::Quat turned_;                 // from the model to the world
    decima::PodLoan loan_;
    std::optional<decima::BodyFrame> body_;
    bool refused_ = false;  // for this action: the pod does not stand where its mover should put it
    std::uint64_t last_ = 0, since_ = 0;
    float farthest_ = 0;
    const char* why_ = "";  // the hands do not have it now
};

std::string CareHandsReport();  // for `care status`

}  // namespace ds2
