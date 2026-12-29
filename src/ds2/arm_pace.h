// The run that his arms keep up follows the VR menu's RunPace. A held breath keeps the ordinary crouched walking pace.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>

#include "core/live.h"

namespace ds2 {

// The factor of a pace after so many seconds more, on its way to what he chose while it is `raised` and back to the game's own.
// Another choice in the menu, also a lower one, comes as slowly as the pace itself: thirty percent in 0.6 s.
inline float PaceNow(float now, bool raised, float percent, float seconds) {
    const float step = .5f * std::clamp(seconds, 0.f, .1f), wanted = raised ? 1 + percent / 100 : 1.f;
    return now + std::clamp(wanted - now, -step, step);
}

void StartArmPace(const live::Host& host);
// Whether the arms run the player now. Once per frame of the headset.
void WantArmPace(bool arms, std::uint64_t now);
// Whether the view is to stay down, for he holds his breath and the game keeps him crouched. `breath.low 0` lets it go by the
// height of the animation alone, as before.
bool BreathKeepsLow();
inline std::atomic<unsigned> g_arm_pace = 100;     // for the status: of the game's own speed, in percent
inline std::atomic<unsigned> g_breath_pace = 100;  // the same for the breath
struct BreathSpeed { std::atomic<int> own = 0, asked = 0, moved = 0; };  // mm/s while it is held: the game's, what the mod makes of it, its mover's
inline BreathSpeed g_breath_speed;
inline std::atomic<unsigned> g_breath_sticks{};

}  // namespace ds2
