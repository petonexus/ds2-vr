// What the player's ordinary walk allows and does, read once per frame for the gestures. `player` is null outside it.
#pragma once

#include <atomic>
#include <cstdint>
#include <optional>

#include "decima/breath_hold.h"
#include "decima/player_run.h"

namespace ds2 {

inline std::atomic<bool> g_breath_open = false, g_running = false, g_run_boosts = false;  // for the status
inline std::atomic<unsigned> g_breaths = 0;  // how many times the game began to hold the breath

inline bool ReadBreathGate(const void* player) {
    const bool open = decima::BreathHoldOpen(reinterpret_cast<std::uintptr_t>(player));
    g_breath_open = open;
    static bool held = false;
    const bool holds = decima::BreathHeld(reinterpret_cast<std::uintptr_t>(player));
    if (holds && !held) ++g_breaths;
    held = holds;
    return open;
}

inline std::optional<core::RunWord> ReadRun(const void* player) {
    const auto run = decima::ReadPlayerRun(reinterpret_cast<std::uintptr_t>(player));
    g_running = run && run->running;
    g_run_boosts = run && run->boosts;
    return run;
}

}  // namespace ds2
