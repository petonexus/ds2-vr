// A ladder or an anchor that the right hand plants by striking down, with the left trigger held for the preview.
#include "core/body_request.h"
#include "xr/body_step.h"

namespace xr {

// The game takes an aim with each sample of the arms, and this is the last word on it.
void BodyFeed::KeepPlantAim(Step& s) {
    // A push of the left stick walks the preview along with the player, so there is no spot to keep.
    const bool calm = s.before == stance_.degrees() && s.physical_keys.right_trigger <= PlacementTriggers::kReleased &&
                      !s.other_buttons && Rests(s.sticks.left);
    // A ladder in both hands is laid by opening them, and a hand that opens falls (body_two_hands.cpp).
    const bool can = s.aiming_hand && placement_.preparing(s.physical_keys.left_trigger) && placement_.plants() && s.grips.aim_right &&
                     s.physical[1] && s.eyes_before_turn.position && (calm || plant_pressed_) && !two_hands_.aim();
    if (!can) return ForgetPlant();
    if (!plant_landed_ && plant_.Follow({s.located, s.physical[1]->position, *s.eyes_before_turn.position, *s.grips.aim_right, plant_accepted_}))
        plant_landed_ = s.now;
    if (plant_.kept()) s.grips.aim_right = plant_.kept();
}

// The reply to that sample. After a stroke the trigger goes down for him, once the game accepts the kept spot.
void BodyFeed::PressPlant(Step& s, core::PadKeys& trigger, const std::optional<core::BuildEquipment>& tool) {
    // A spot that the game has not taken by then is refused. The game reads its button for a few frames, and the hand is still on
    // its way down while the game takes the ladder over.
    constexpr std::uint64_t kAskMs = 300, kPressMs = 150, kKeepMs = 400;
    if (s.duplicate) return;
    plant_accepted_ = tool && tool->ready && tool->hand_projected && tool->accepts;
    if (!plant_landed_) return;
    if (!plant_pressed_) {
        if (s.now - plant_landed_ > kAskMs) return ForgetPlant();
        if (!plant_accepted_) return;
        plant_pressed_ = s.now;
        Did(core::Taken::LadderTool, "Plant");
        walking_ticks_[1] = {.7f, 45};
    }
    if (s.now - plant_pressed_ < kPressMs) trigger.right_trigger = 255;
    else if (s.now - plant_pressed_ > kKeepMs) ForgetPlant();
}

void BodyFeed::ForgetPlant() {
    plant_.Cancel();
    plant_landed_ = plant_pressed_ = 0;
}

}  // namespace xr
