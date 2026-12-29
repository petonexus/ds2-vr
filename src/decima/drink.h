// Drinking from the canteen as the game's own wheel of items asks for it: a bit of the plugin that takes things up, which begins
// the drink as soon as the player may. It is no action of its own: the player goes on walking while he drinks.
#pragma once

#include <cstdint>
#include <optional>

#include "decima/arm_pose.h"

namespace decima {

struct DrinkTables {
    std::uintptr_t controller, equipment, plugin, state;
};
std::optional<DrinkTables> ResolveDrinkTables() noexcept;

struct DrinkState {
    bool walks = false;     // the player is on foot with nothing else to do
    bool drinks = false;    // it runs now
    bool asked = false;     // the bit is up and the drink has not begun
    bool carried = false;   // the player has the canteen on him
    std::optional<BodyFrame> place;  // of the canteen, in the world
};
std::optional<DrinkState> ReadDrink(std::uintptr_t player, const DrinkTables& tables) noexcept;
struct CanteenWater {
    float water = 0, holds = 0;  // what is in it, and how much goes in
};
CanteenWater ReadCanteenWater(std::uintptr_t player) noexcept;  // for a player that ReadDrink knows: reads the whole inventory
// On the game's thread. Asks for a drink where the game could begin one, or takes the wish back.
bool AskToDrink(std::uintptr_t player, const DrinkTables& tables, bool wanted) noexcept;

}  // namespace decima
