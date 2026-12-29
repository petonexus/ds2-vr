// What the game asks of its gamepad's motors, given to both controllers of the headset, with the mod's own ticks over it.
#pragma once

#include <cstdint>

#include "core/rumble.h"
#include "xr/touch_input.h"

namespace xr {

class Vibrator {
public:
    // Once per frame, after the controllers were read. Each hand feels the motor of its side, and a tick given to it. A hand
    // whose place the runtime does not know is still, and so are both while another program has the focus.
    void Give(TouchInput& touch, const ControllerFrame& frame, const core::Motors& motors, std::uint64_t now,
              const PerHand<core::Tick>& ticks = {});
    void Stop(TouchInput& touch);  // before the session ends
    // The player's own strength for all that the hands feel, from 0.1 to 1.5 of what the mod gives; past full is full.
    void SetStrength(float strength);

private:
    PerHand<core::HandHaptics> hands_;
    std::uint64_t now_ = 0;
    float strength_ = 1.0f;
};

}  // namespace xr
