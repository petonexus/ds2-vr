// No rain on a lens before two eyes: there is no lens, and the drops hang in one eye and blur what is behind them. Issue 63.
#pragma once

#include <cstddef>
#include <string_view>

#include "core/live.h"

namespace ds2 {

// The drops are out only while both eyes are drawn. In the game's own flat picture they are the game's.
void StartLensDrops(const live::Host& host);
void StopLensDrops();
// `effects`: which particle effects run, and one of them taken out, on the bench. See effect_list.h.
bool EffectsCommand(std::string_view request, char* answer, std::size_t size);

}  // namespace ds2
