// The length of the ladder that the preview shows, by both hands. The left trigger holds the preview as ever.
#include <algorithm>
#include <optional>

#include "core/body_request.h"
#include "core/ideas.h"
#include "xr/body_step.h"

namespace xr {

// After the triggers of the tool are known. Its button is the one of the controller, X.
void BodyFeed::StretchLadder(Step& s, const std::optional<core::BuildEquipment>& tool) {
    if (s.duplicate) return;
    if (!core::Ideas::On(core::Idea::Ladder) || !InWorld() || held_ || !focused_ || !placement_.plants() || !placement_.previewing()) return ladder_length_.Cancel();
    // A hand that strikes down plants what the preview shows, and its way down is no pull.
    const bool pulls = !plant_.kept() && !plant_landed_ && !s.centred && !ledge_pull_.holding();
    core::LadderLength::Sample now{s.now, {}, {}, tool ? tool->long_ladder : std::nullopt};
    for (std::size_t side = 0; side < now.hands.size(); ++side) {
        const auto& input = side ? s.controllers.input.right : s.controllers.input.left;
        if (!pulls || !s.physical[side] || !input.active || input.squeeze_inactive) continue;
        now.hands[side] = s.physical[side]->position;
        now.grips[side] = side ? two_hands_.left() ? 1 : std::max(input.squeeze, wheel_fist_) : input.squeeze;  // it carries the ladder, open or closed
    }
    if (ladder_length_.Follow(now)) s.pad.keys.buttons |= core::kPadX, Did(core::Taken::LadderTool, "LadderApart");
}

}  // namespace xr
