// Arms that swing as in a run ask for the game's own run, while the left stick says where to.
#include <algorithm>
#include <cmath>

#include "xr/body_step.h"
#include "xr/pad_sample.h"

namespace xr {

void BodyFeed::Run(Step& s) {
    constexpr float kFull = 32767, kPushed = .5f, kBeginsPushed = .35f, kStaysPushed = .25f, kClosed = .4f;
    constexpr std::uint64_t kBlinkMs = 300;  // the game's word on the player's action can be missing for a few frames
    if (s.on_foot) on_foot_at_ = s.located;
    const bool foot = s.foot = s.on_foot || (InWorld() && focused_ && !held_ && !s.centred && !vehicle_ && !on_zipline_ &&
                                             s.located >= on_foot_at_ && s.located - on_foot_at_ <= kBlinkMs);
    auto stick = s.sticks.left;
    if (!s.physical[0] && (arm_run_.running() || run_carry_.on()) && focused_) {
        // A left hand behind the hip is out of the cameras' sight for a moment. Its thumb still says where to.
        auto seen = s.controllers;
        seen.pose.left.grip.valid = seen.pose.left.grip.tracked = true;
        core::PadSample walking{s.now, PadSticksFromFrame(seen)};
        stick = walking.sticks.left;
        ForTheWorld(walking);
        if (foot) s.pad.sticks.left = walking.sticks.left;
    }
    const float push = std::hypot(stick.x / kFull, stick.y / kFull);
    // A run that the arms began is theirs to end, also after the thumb has slipped and come back less far.
    // While the arms swing his thumb only gets half as far, so that much is enough beside arms that run.
    run_pushed_ = push >= (run_pushed_ || run_press_.ours() ? kStaysPushed : arm_run_.running() ? kBeginsPushed : kPushed);
    const auto carries = [&](std::size_t side) { return hand_uses_[side] == core::HandUse::Cargo; };
    const auto pressed = [&](const HandInput& hand) { return std::max(hand.squeeze, hand.trigger) > kClosed; };
    // A gun that is only carried swings with the arm. One that is used does not, and neither does a grenade in a closed hand.
    const bool gun = s.gun_used = armed_ && (aiming_ || sight_ || pressed(s.controllers.input.right) || s.carrying || s.awaiting_reload || seating_);
    const bool grenade = grenade_ && (pressed(s.controllers.input.right) || grenade_grip_.Throwing());
    // A ladder, a rope or a kit in the hand swings with the arm too. Only while its preview is up, or a finger asks for one, the
    // hands show where it goes. He pumped both arms for five seconds with the rope in his hand and got 3 metres a second out of
    // 5.8 (session S015, voice 33:45).
    const bool building = placement_.preparing(s.physical_keys.left_trigger) || two_hands_.aim() ||
                          (placement_.owns_triggers() && s.physical_keys.right_trigger > PlacementTriggers::kPressed);
    // The game stands a crouched player up to run, and only the player's own click asks for that. The game's stance says so and
    // not the height of the eyes: uphill and in a fight the animation leans as low as a crouch.
    const bool free = foot && !on_ladder_ && !on_rope_ && !zipline_grips_ && !s.strap_in_use && !s.guarding && !gun && !grenade &&
                      !ledge_pull_.holding() &&
                      !(carries(0) && carries(1)) && !building && !(run_word_ && run_word_->crouched) &&
                      !fist_strike_.Waiting(s.located);
    if (free) {
        const auto& eyes = s.eyes_before_turn;
        std::array<std::optional<core::Vec3>, 2> hands;
        for (std::size_t i = 0; i < hands.size(); ++i) if (s.physical[i]) hands[i] = s.physical[i]->position;
        arm_run_.Follow(s.located, eyes.rotation && eyes.position ? std::optional(core::Pose{*eyes.rotation, *eyes.position}) : std::nullopt,
                        hands, grenade_ || carries(0) || carries(1));
    } else if (!fist_strike_.RunsOn(s.located)) arm_run_.Cancel();  // a punch at somebody he runs at lets the run be, up to him
    // Both arms thrown up meanwhile are a jump, on the button that the click of the right stick has. The arms alone say so
    // and hold nothing.
    std::array<std::optional<core::Vec3>, 2> hands;
    for (std::size_t i = 0; i < hands.size(); ++i) if (s.physical[i]) hands[i] = s.physical[i]->position;
    // A gun that is only carried goes up with them.
    const bool jumps = free && run_pushed_ && !grenade_ && !carries(0) && !carries(1) && !magazines_.pickup;
    if (arm_jump_.Follow(s.located, s.eyes_before_turn.position, hands, run_word_ && run_word_->running, jumps))
        s.pad.keys.buttons |= core::kPadA;
    const bool air = arm_jump_.InAir(s.located);
    if (air) {
        forearms_ = {};
        s.guarding = false;
        s.swinging = true;  // a fist on its way up strikes nobody
        buttons_.CancelScan(s.pad.keys);
    }
    // Arms that wind up for it, and those that come down from it, do not swing. The run goes on.
    const bool runs = run_carry_.Follow(s.located, s.eyes_before_turn.position, hands, arm_run_.running(), air, jumps) || arm_run_.running();
    s.against = run_pushed_ && arm_run_.against();
    s.runs = run_pushed_ && (runs || moves_.keeps_run);
}

// Move has now seen this frame's hands. Let them brace without a click ending the run when the swing stops.
void BodyFeed::PressRun(Step& s) {
    constexpr float kFull = 32767;
    const bool runs = arm_run_.running() || run_carry_.on() || moves_.keeps_run;
    s.runs = run_pushed_ && runs;
    // The game runs as fast as the stick is pushed. On a hand that swings the thumb pushed it by .5 to .6, which made 2 to 3
    // metres a second out of 5.8 (session S017, voice 2125 s). The arms say how hard, so the thumb only says where to.
    if (const float length = std::hypot(s.pad.sticks.left.x / kFull, s.pad.sticks.left.y / kFull); (s.runs || s.against) && length > .1f) {
        const auto full = [&](std::int16_t axis) { return static_cast<std::int16_t>(std::clamp(axis / length, -kFull, kFull)); };
        s.pad.sticks.left = {full(s.pad.sticks.left.x), full(s.pad.sticks.left.y)};
    }
    // In the air the game may say that he does not run. A press then could end the run that he lands in, so none is made before the
    // arms swing again.
    auto word = s.foot ? run_word_ : std::nullopt;
    if (word && runs && (arm_jump_.InAir(s.located) || !arm_run_.running())) word->running = true;
    // From there the stick is let go for the blow, and that ends the run. Its own button would go down beside B.
    const bool stands = fist_strike_.Waiting(s.located) && !fist_strike_.RunsOn(s.located);
    const auto out = run_press_.Follow(s.now, runs, run_pushed_ && !stands, (s.physical_keys.buttons & core::kPadLeftStick) != 0,
                                       word);
    if (out.press) s.pad.keys.buttons |= core::kPadLeftStick;
    if (out.still) s.pad.sticks.left = {};
}

// The game takes a closed fist for a hand on a strap and braces the player. Arms that swing hold no strap. With the balance
// at stake or with something in the hand its trigger stays as it is. After everything else that closes a hand.
void BodyFeed::OpenRunningHands(Step& s) const {
    if (armed_ || grenade_ || s.previous_warning) return;
    if (hand_uses_[0] != core::HandUse::Cargo) s.pad.keys.left_trigger = 0;
    if (hand_uses_[1] != core::HandUse::Cargo) s.pad.keys.right_trigger = 0;
}

}  // namespace xr
