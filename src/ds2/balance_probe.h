// A look at the player's balance while the game runs, to learn which way the lean goes and what the straps do to it.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "core/live.h"
#include "decima/balance.h"

namespace ds2 {

// The answer of `balance` for what ReadBalance gave: one line of JSON.
std::string BalanceJson(const std::optional<decima::BalanceState>& state);
// A trial's stand-in for the lean, on the development host only: no scene pulls the player over. "set balance.lean 0.8" is a pull
// to the right, and zero gives the game's own back. Only what the hands feel and see follows it: the game never learns of it.
void StartBalance(const live::Host& host);
std::optional<float> TrialLean();
// The balance and vitals commands read the current on-foot player only.
bool BalanceCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
