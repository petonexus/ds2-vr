// The canteen on the player's body: where it hangs, what is in it, and the drink that the game's wheel of items asks for.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

namespace live { struct Host; }

namespace ds2 {

struct HandsNow;
void StartDrinks(const live::Host& host);
// After each update in which the tracked hands posed the player's model, on the game's thread.
void FeelCanteen(std::uint64_t now, const HandsNow& hands);
// The game has put the canteen into the left hand to drink, so its own fingers go round it. The game's thread.
bool CanteenInHand(std::uint64_t now);
// What the wheel of items shows of the canteen, or nothing for a player who has none on him. Reads his whole inventory. The game's thread.
struct CanteenStock {
    std::uint8_t percent = 0;
    bool empty = false;
};
std::optional<CanteenStock> CanteenForWheel(std::uintptr_t player);
// "drink status" says where the canteen is from the player's place on the floor and how far the left palm is from it. "drink ask"
// says the same and has the game drink. "drink note" writes the rest of its line to the log. On any thread.
bool DrinkCommand(const char* request, char* answer, std::size_t size);

}  // namespace ds2
