// The prompts on X, Y and B that a reaching hand may answer on foot, from what the pad has selected (ride_offer.h), and the words
// that the game's own interface has for them. Read only, and nothing is called.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "core/prompt_list.h"
#include "decima/ride_offer.h"

namespace decima {

// In the order of X, Y and B. Nothing at all when the look proves nothing, for then nobody knows what else a press would do. A prompt is
// `ready` when a press of its button, as a tap or held, does this and nothing else that the game has on that button on foot. The X that
// ReadRideOffer names is so already without another prompt on X: the hand has pressed it since the first step of issue 152.
std::optional<core::PromptList> ReadPrompts(std::uintptr_t player, const RideTables& tables, const MechanicsOffers& offers) noexcept;

// Where the interface keeps the words of its prompts. Nothing in another build: then the mod has its own words.
struct PromptText {
    std::uintptr_t manager_slot, manager, profile;  // the local player's entry
    std::uintptr_t hud, words, text;                // DSUIHUDResource, DSUIActionIconHUDLocalizedResource, LocalizedTextResource
};
std::optional<PromptText> ResolvePromptText() noexcept;
// In the language of the game. Empty when any step of the way is not what it should be.
std::array<char, 64> ReadPromptName(std::uintptr_t pad, unsigned key, const PromptText& tables) noexcept;

}  // namespace decima
