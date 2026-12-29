#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <string>

#include "core/live.h"
#include "core/preview_mark.h"
#include "decima/placement.h"
#include "decima/placement_aim.h"
#include "decima/gun_aim.h"

namespace ds2 {

void StartPlacementAim(const live::Host& host, const decima::GunTables& tables);
void StopPlacementAim();
void FollowPlacementAim(std::uintptr_t player, decima::Gun tool, std::uint64_t tick, const core::Pose& aim,
                        const decima::BodyFrame& hand);
void ClearPlacementAim();
bool PlacingByHand(std::uintptr_t player, decima::Gun tool, std::uint64_t now, const core::Pose& aim);
// What to show at the preview of the held tool: the name of a structure over it, or a mark on the spot of an anchor, whose own
// preview is a see-through grey stake where the game would build it.
struct PreviewLabel {
    unsigned category;
    core::Vec3 target;  // in the same centred frame as the accepted placement aim
    bool can_cycle;
    bool mark = false, refused = false;  // the anchor's, and whether the game would not build it there
};
inline std::atomic<std::uint64_t> g_preview_guides = 0;  // frames with a mark or a name in the headset, for the status
// Everything but the target. None for the other tools, and while the game shows no settled preview.
std::optional<PreviewLabel> LabelOf(const decima::Placement& read);
// Whether the game would build this tool's preview if the right trigger were pressed now. False when it cannot tell.
bool WouldBuild(const std::optional<decima::Placement>& read, decima::Gun tool);
// Whether the preview of this ladder is the long one. Nothing for the other tools, or while no settled preview says so.
std::optional<bool> LongLadder(const std::optional<decima::Placement>& read, decima::Gun tool);
// Whether the hand still sweeps from the ray that placed the preview. The label stands where that ray put it, so a fast hand
// must not make it blink. A turn of the body, a new centre or another hand is no sweep.
bool SameSweep(const core::Pose& used, const core::Pose& now);
std::optional<PreviewLabel> CurrentPreview(std::uintptr_t player, std::uint64_t now, const core::Pose& aim);
std::string PlacementAimReport(std::uintptr_t preview);

}  // namespace ds2
