// The arms as a shield. The game guards while its two triggers are held, so a block with both fists holds them, each hand its own.
// Its reply says whether they may: on foot, nothing drawn, the hand free (core::ShieldHands). What runs after this may take the
// keys away again: a blow needs both triggers let go (xr/fist_strike.h), and so do a grenade and a tool that was just put away.
#include "core/body_request.h"
#include "xr/body_step.h"

namespace xr {

void BodyFeed::RaiseArms(Step& s) {
    const bool allowed = InWorld() && !held_ && focused_ && !ledge_pull_.holding() && !breath_.holds(0) && !breath_.holds(1) &&
                         !s.controllers.input.left.menu;
    const auto& eyes = s.eyes_before_turn;
    const auto head = eyes.rotation && eyes.position ? std::optional(core::Pose{*eyes.rotation, *eyes.position}) : std::nullopt;
    const auto arm = [&](std::size_t side) {
        const auto& curl = s.grips.curls[side];
        const float closed = forearms_.raised() ? .35f : .6f;
        return core::ForearmGuard::Arm{s.physical[side], hand_uses_[side] == core::HandUse::Cargo, curl.grip >= closed && curl.index >= closed};
    };
    const bool before = forearms_.raised();
    if (allowed) forearms_.Track(s.located, head, {arm(0), arm(1)});
    else forearms_ = {};
    s.guarding = forearms_.raised();
    // The hands feel that the block counts, as nothing on the screen says so.
    if (s.guarding && !before && s.on_foot && !armed_ && !grenade_) walking_ticks_ = {core::Tick{.35f, 25}, core::Tick{.35f, 25}};
    if (!s.guarding) shielding_ = {};  // here and not with the keys: those are left out of a frame that has none
}

void BodyFeed::PressGuard(Step& s) {
    if (!s.guarding || cargo_strike_.Swinging()) return;  // the game takes a blow with a crate only from a free other hand
    // A reply that does not come keeps the arms where they are for a moment. The second sample of a tick changes nothing.
    constexpr std::uint64_t kSilentMs = 200;
    if (s.arms.starts_with("{\"ok\": true")) {
        shielding_ = core::ShieldHands(s.arms, shielding_);
        shielded_at_ = s.now;
    } else if (!s.duplicate && s.now - shielded_at_ > kSilentMs) shielding_ = {};
    if (shielding_[0]) s.pad.keys.left_trigger = 255;
    if (shielding_[1]) s.pad.keys.right_trigger = 255;
}

}  // namespace xr
