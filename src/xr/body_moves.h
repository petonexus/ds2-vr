// The recognisers of body_moves.cpp, which let a move of the body or a hand take the place of a button.
#pragma once

#include <cstdint>

#include "core/canteen_drink.h"
#include "core/care_hold.h"
#include "core/hand_reach.h"
#include "core/hand_signs.h"
#include "core/head_moves.h"
#include "core/low_hand.h"
#include "core/open_arms.h"
#include "core/prompt_pick.h"
#include "core/shake_free.h"
#include "core/strap_glove.h"
#include "core/wheel_action.h"

namespace xr {

struct BodyMoves {
    core::NeckPath path;
    core::KneeHop hop;
    core::SideStep step;
    core::WristTouch menu;
    core::HipReturn holster;
    core::ReachUse reach;
    core::PromptPick pick;  // in its place while the game's prompts are known
    core::PackPull pack;
    core::StrapGloves straps;
    unsigned steadies = 0;  // hands that closed on a strap while he lost his balance, or had it then, until they open
    core::OpenArms open_arms;
    std::uint64_t caught_at = 0;  // allow the second grip to join the first in a run
    bool keeps_run = false;
    core::ShakeFree shake;
    bool clung = false;  // the last arms reply: something holds him
    core::CareHold care;
    core::CanteenDrink drink;
    core::LowHand low;
    core::ThumbUp likes;
    core::ActionHold action;  // what he chose in the wheel's Actions
    std::uint64_t dry_at = 0;   // when a hand wanted to drink from an empty canteen
    std::uint16_t pressed = 0;  // the buttons that these held in the last frame
};

}  // namespace xr
