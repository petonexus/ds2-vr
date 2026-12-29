// What the game says of the turbo of the board under the player. The Drive state's update notes it, on the game's thread, and the
// headset's frame reads it for the gesture (core/board_boost.h).
#pragma once

#include <atomic>
#include <cstdint>
#include <optional>

#include "decima/board_boost.h"

namespace ds2 {

inline std::atomic<std::uint64_t> g_board_turbo = 0;  // its time, then whether the button is a switch, then whether it is on
inline std::atomic<unsigned> g_turbos = 0;            // how many times it went on, for the status
inline const std::atomic<double>* g_knees = nullptr;  // `board.turbo 0` leaves the turbo to the stick alone

inline void NoteBoardTurbo(const void* state, const void* player, std::uint64_t now) {
    const auto word = decima::ReadBoardBoost(state, player);
    const auto before = g_board_turbo.load(std::memory_order_relaxed);  // this thread alone writes it
    // One reading that fails leaves no time, so nothing is fresh, and whether it was on, so that the same turbo is not counted again.
    g_board_turbo.store(word ? now << 2 | (word->toggles ? 2u : 0u) | (word->on ? 1u : 0u) : before & 3, std::memory_order_relaxed);
    if (word && word->on && !(before & 1)) ++g_turbos;
}

// The game's thread may have noted it after the frame took its `now`, so a little later is as fresh as a little earlier.
inline std::optional<core::BoostWord> BoardTurbo(std::uint64_t now) {
    constexpr std::uint64_t kFreshMs = 200;
    const auto noted = g_board_turbo.load(std::memory_order_relaxed);
    if (const auto at = noted >> 2; !at || (now > at ? now - at : at - now) > kFreshMs) return {};
    return core::BoostWord{(noted & 1) != 0, (noted & 2) != 0};
}

// The same for his knees, which press nothing while they do not hear it.
inline std::optional<core::BoostWord> KneeTurbo(std::uint64_t now) {
    return g_knees && g_knees->load() != 0 ? BoardTurbo(now) : std::nullopt;
}

}  // namespace ds2
