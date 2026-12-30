// The body and the hands in place of a button, on foot. Each gesture asks for the button that the game has for it, so the game
// decides as ever whether it may be, and the button on the controller goes on working.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "xr/body_step.h"

namespace xr {

void BodyFeed::Move(Step& s, bool cargo_list) {
    auto& m = moves_;
    const auto& eyes = s.eyes_before_turn;
    const auto head = eyes.rotation && eyes.position ? std::optional(core::Pose{*eyes.rotation, *eyes.position}) : std::nullopt;
    // While the care action runs, its own word says that he stands there. The arms may say nothing of him then.
    const bool cares = m.care.active() && InWorld() && focused_ && !held_ && !s.centred && vehicle_ != true && !on_zipline_;
    if ((!s.foot && !cares) || on_ladder_ || on_rope_ || ledge_pull_.holding() || s.controllers.input.left.menu || s.carrying || placement_.owns_triggers()) {
        auto care = m.care;  // it may go on after a menu
        care.Pause();
        const auto menu = m.menu;
        m = {};
        m.care = care;
        m.menu = menu;
        TouchWatchOffFoot(s, head);
        return;
    }
    const auto axes = head ? core::FloorAxesOf(*head) : std::nullopt;
    const auto neck = axes ? std::optional(core::NeckUnder(*head, *axes)) : std::nullopt;
    if (neck) m.path.Add(s.located, *neck);

    const auto carries = [&](std::size_t side) { return hand_uses_[side] == core::HandUse::Cargo; };
    core::SignHands hands;
    std::array<std::optional<core::Vec3>, 2> places;
    for (std::size_t side = 0; side < 2; ++side) {
        const auto& input = side ? s.controllers.input.right : s.controllers.input.left;
        const bool there = s.physical[side] && input.active && !input.squeeze_inactive && !input.trigger_inactive;
        // A finger on the trigger is a hand on its strap for the game.
        const bool free = (hand_uses_[side] == core::HandUse::Free || hand_uses_[side] == core::HandUse::Strap) && !near_cargo_[side];
        hands[side] = {there ? s.physical[side] : std::nullopt, s.grips.curls[side], input.thumb_known, free};
        if (s.physical[side]) places[side] = s.physical[side]->position;
    }
    const bool light = !grenade_ && !carries(0) && !carries(1) && !magazines_.pickup, empty = light && !armed_;
    const bool fights = fist_strike_.Waiting(s.located);
    const bool breath = breath_.holds(0) || breath_.holds(1);
    // The hands have nothing else to do, and the arms neither swing nor guard. Arms that begin a run may still jump out of the walk.
    const bool calm = !fights && !breath && !s.swinging && !s.against && !arm_jump_.InAir(s.located), quiet = calm && !s.runs, idle = empty && quiet;

    std::uint16_t out = m.action.Buttons(s.located);
    const auto press = [&](bool held, core::PadButton button) { if (held) out |= button; };

    // Hop, also with a gun that is only carried. It needs no stick: he jumps where he stands, or where he walks to. Out of a crouch it
    // waits until the game is up.
    press(m.hop.Follow(s.located, head ? std::optional(head->position) : std::nullopt, m.path, places,
                       light && calm && !s.gun_used && !s.guarding && !s.strap_in_use, crouched_.value_or(false), edge_lit_), core::kPadA);
    if (m.hop.InAir(s.located)) {  // as for the jump out of a run, in body_run.cpp
        forearms_ = {};
        s.guarding = false;
        s.swinging = true;
        buttons_.CancelScan(s.pad.keys);
    }

    // Dodge, behind raised forearms.
    m.step.Follow(s.located, m.path, axes, s.guarding && !armed_ && !grenade_ && !fights);
    press(m.step.Presses(s.located), core::kPadA);
    if (const auto way = m.step.Stick(s.located)) {
        s.pad.sticks.left = {static_cast<std::int16_t>(*way * 32767), 0};
        s.moves = true;
    }

    // The game's menu, by a finger on the watch. The press is made where the menu button's is, which knows when the game misses one.
    const bool touched = m.menu.Follow(s.located, head, hands, idle && !s.strap_in_use && !wheel_open_);
    menu_touched_ |= touched;

    // Gun away, by one squeeze at the hip, also with an empty gun that waits for its magazine. The pull of core/hip_draw.h takes
    // it out again, once this hand has opened.
    const bool away = m.holster.Follow(s.located, head, axes, hands[1], armed_ && !aiming_ && !seating_, !grenade_ && !fights);
    press(away, core::kPadRight);
    if (away && armed_) Did(core::Taken::Gun, "GunAway");

    // Like, by a closed hand held out with its thumb up. The game answers whether it has a like on offer, and gives it without a button:
    // its View button, pressed for a moment, is a call for help and no like (run S031, 003). Where one is on offer that hand
    // closes on none of the prompts beside it. A case of another player can be liked as well, and there the game always offers to take it
    // too: only a hand that it calls near a piece is about to take that (`free` above). In run S019 any offer of a piece kept the sign
    // from being heard, 30:43 to 30:51.
    const bool gathers = idle && !s.strap_in_use && !s.guarding && !correction_ && !s.previous_warning && !m.pack.taking() && !m.care.holds();
    const bool by_cargo = near_cargo_[0] || near_cargo_[1] || cargo_prompt_[0] || cargo_prompt_[1];
    if (const auto side = m.likes.Follow(s.located, head, axes, hands, gathers); side && ask_("like ask").find("\"taken\": true") != std::string::npos)
        walking_ticks_[*side] = {.35f, 25}, liked_ = *side;
    const bool likes = (m.likes.shows(0) || m.likes.shows(1)) && ask_("like look").find("\"offered\": true") != std::string::npos;

    // Use, by an open hand that reaches out and closes. A hand that closes beside a piece of cargo wants the piece and not the
    // truck behind it, also before the game says "near" of that very hand.
    if (prompts_) out |= PickPrompt(s, head, axes, hands, quiet && !likes && !armed_ && !grenade_ && !magazines_.pickup && !s.strap_in_use && !s.guarding);
    else press(m.reach.Follow(s.located, head, axes, hands, use_offer_,
                         idle && !likes && !s.strap_in_use && !s.guarding && !by_cargo, truck_target_),
          core::kPadX);

    // Both open hands at the mouth (core::MouthCall) press nothing: the player holds them so for a moment before he closes them
    // to hold his breath (run S006, 1016 s), and a call there would give him away.

    // Backpack off, by both straps. Somebody who falls pulls both straps as hard as he can, and keeps his backpack. Beside a free
    // piece of cargo the same held button is the game's cargo menu.
    press(m.pack.Follow(s.located, head, axes, hands, backpack_, idle && !s.guarding && !correction_ && (m.pack.taking() || !lean_.side()) && !near_cargo_[0] && !near_cargo_[1]),
          core::kPadY);
    s.moves |= m.pack.taking();

    // Held fast, by strong strokes of either hand to and fro. The game wants its button pressed over and over, and the button on the
    // controller goes on doing it.
    if (m.shake.Follow(s.located, places, m.clung && !aiming_, s.pad.keys.buttons & core::kPadB)) s.pad.keys.buttons |= core::kPadB;
    const bool shakes = m.shake.Shakes(s.located);

    // Gloves that hold the straps, but not those of hands that shake.
    const auto before = m.straps.holding();
    m.straps.Follow(s.located, head, axes, hands, at_straps_,
                    backpack_ && !armed_ && !grenade_ && !breath && !s.guarding, m.pack.taking() || shakes, correction_ || s.previous_warning);
    // The game asks for the strap of one side by its own button, and the prompt names the grip of that hand (ds2/prompt_icons.cpp).
    m.steadies = (m.steadies | (s.previous_warning ? 3u : 0u)) & m.straps.holding();

    // On the move either gesture holds both straps before the first warning. A fist pumping in a run does neither.
    const bool moving = !Rests(s.sticks.left) || s.runs;
    const bool balance = backpack_ && empty && !fights && !breath && !s.guarding && !m.pack.taking() && !shakes &&
                         !m.hop.InAir(s.located) && !arm_jump_.InAir(s.located) && !by_cargo &&
                         (hands[0].free || at_straps_[0]) && (hands[1].free || at_straps_[1]);
    const bool spread = m.open_arms.Follow(s.located, head, axes, hands, correction_ || s.previous_warning || lean_.side(), moving, balance, arm_reach_);
    m.keeps_run = false;
    if (balance) {
        const auto grips = [&](std::size_t i) {
            const auto& input = i ? s.controllers.input.right : s.controllers.input.left;
            return (m.straps.holding() & (1u << i)) && input.active && !input.squeeze_inactive && !input.trigger_inactive &&
                   hands[i].curl.index < core::StrapGloves::kOpen;
        };
        const unsigned caught = (grips(0) ? 1u : 0u) | (grips(1) ? 2u : 0u);
        s.caught_straps = caught & ~before;
        if (s.caught_straps) m.caught_at = s.located;
        s.braced = spread || (moving && caught == 3);
        // The first hand can stop swinging a little before the second. Neither gesture may start a run by itself.
        const bool joining = caught && m.caught_at && s.located >= m.caught_at && s.located - m.caught_at <= 250;
        m.keeps_run = run_pushed_ && run_press_.ours() && run_word_ && run_word_->running && !run_word_->crouched &&
                      (m.open_arms.spreading() || s.braced || joining);
    }
    s.moves |= s.braced || s.caught_straps || m.steadies;
    s.swinging |= s.braced;  // these hands strike nobody

    // The care action, by both hands at the base of the pod. Asking makes the game offer it, so it is asked only while they hold
    // there, or while the game keeps both hands busy, which can be this action after a menu.
    const bool busy = hand_uses_[0] == core::HandUse::Busy && hand_uses_[1] == core::HandUse::Busy && !armed_;
    const auto* ask = m.care.asks() ? "care ask" : m.care.leaves() ? "care leave" : "care status";
    const auto word = m.care.listens() || busy ? core::ReadCareWord(ask_(ask)) : core::CareWord{};
    const auto care = m.care.Follow(s.located, head, axes, hands, word, idle && !s.guarding && !s.strap_in_use &&
                                    !correction_ && !s.previous_warning && !crouched_.value_or(false) && Rests(s.sticks.left) &&
                                    !m.pack.taking());
    press(care.start, core::kPadDown);
    if (care.stop) s.pad.keys.buttons |= core::kPadX;
    if (care.answer > 0) walking_ticks_ = {core::Tick{care.answer, 40}, core::Tick{care.answer, 40}};
    if (care.stick && Rests(s.sticks.left)) s.pad.sticks.left = {0, static_cast<std::int16_t>(*care.stick * 32767)};
    if (m.care.holds()) {
        s.swinging = true;  // these hands strike nobody
        s.moves = true;
    }

    // The canteen, by a fist that goes to the mouth twice, or the one from the wheel by any hand that comes there. The game says what is in it
    // between the two.
    const auto canteen = m.drink.listens() ? std::optional(core::ReadCanteenWord(ask_("drink status"))) : std::nullopt;
    const bool rests = quiet && !s.guarding && !s.strap_in_use && !m.pack.taking() && !m.care.holds();
    if (m.drink.Follow(s.located, head, hands, canteen, rests && empty, rests && light)) {
        ask_("drink ask");
        walking_ticks_[0] = {.35f, 25};
    } else if (m.drink.counts()) {
        walking_ticks_[0] = {.2f, 20};
        ask_("drink note the left hand came to the mouth closed, once more and he drinks");
    }
    if (m.drink.dry()) m.dry_at = s.now, walking_ticks_[0] = {.35f, 60};
    if (m.drink.missed() && empty) ask_("drink note " + m.drink.missed()->Text());

    s.pad.keys.buttons |= out;
    // One pulse says that a gesture was understood.
    if ((out & ~std::exchange(m.pressed, out)) || touched) walking_ticks_ = {core::Tick{.35f, 25}, core::Tick{.35f, 25}};

    // Collect, by an open hand that is held low and out while he walks. Only that hand feels it, so this is no part of `out`.
    // The right hand already browses the cargo list. Leave the left hand and the previous tap's cooldown alone.
    if (cargo_list) hands[1].free = false;
    // A brace can dip into the first three centimetres of the collection zone. Count the hold only after release.
    if (m.low.Follow(s.located, head, axes, hands, !Rests(s.sticks.left), collects_, gathers && !by_cargo && !s.braced))
        s.pad.keys.buttons |= core::kPadY;
    if (const auto side = m.low.took()) walking_ticks_[*side] = {.35f, 25};
}

// The watch asks for the game's menu in the truck, on the motorcycle and on the board as it does on foot. A hand on the lever, the
// bar or the wheel drives and points at nothing. In S015 he touched it three times at the wheel of the truck (25:14 to 25:27
// of the voice) and nothing heard him; core::WristTouch finds those three in that ride and in the one on the motorcycle, and no more.
// At a place of his room the game's menu is the terminal on that wrist, and the same touch opens it ("igual no jogo normal", he said on
// 26 December 2026). In 154 s there, over two sessions, it finds eight touches, none before he looked for the terminal.
void BodyFeed::TouchWatchOffFoot(const Step& s, const std::optional<core::Pose>& head) {
    const bool here = ((vehicle_ == true && InWorld()) || InRoom()) && focused_ && !held_ && !s.centred && !s.leaving && !s.controllers.input.left.menu;
    const bool drives = lever_.Holding() || bars_.Any() || wheel_.Holding();
    core::SignHands hands;
    for (std::size_t side = 0; side < 2; ++side) {
        const auto& input = side ? s.controllers.input.right : s.controllers.input.left;
        const bool there = s.physical[side] && input.active && !input.squeeze_inactive && !input.trigger_inactive;
        hands[side] = {there ? s.physical[side] : std::nullopt, s.grips.curls[side], input.thumb_known, false};
    }
    const bool cargo = hand_uses_[0] == core::HandUse::Cargo || hand_uses_[1] == core::HandUse::Cargo;
    if (!moves_.menu.Follow(s.located, head, hands, here && !drives && !armed_ && !grenade_ && !cargo && !wheel_open_)) return;
    menu_touched_ = true;
    walking_ticks_ = {core::Tick{.35f, 25}, core::Tick{.35f, 25}};
}

// After everything else that has a say in the triggers.
void BodyFeed::PressMoves(Step& s) const {
    if (armed_ && moves_.holster.Squeezes(s.located)) s.pad.keys.left_trigger = 0;  // the closed grip and an empty gun ask to aim
    for (std::size_t side = 0; side < 2; ++side) {
        auto& trigger = side ? s.pad.keys.right_trigger : s.pad.keys.left_trigger;
        // Hands that take the backpack off, hold the pod or have the canteen at the mouth hold no strap.
        if (moves_.pack.taking() || moves_.care.holds() || (moves_.drink.drinks() && !side)) trigger = 0;
    }
}

}  // namespace xr
