// Gives first person back before the game sees a Start, because the game opens no menu for one that it gets in first person.
#pragma once

#include <cstdint>

#include "core/pad_lease.h"

namespace core {

// Forwards a held Start at most once, and never replays a tap after the player's release.
class StartGate {
public:
    static constexpr std::uint64_t kWaitMs = 250;

    // Once per poll. `keeps_view`: this hold is no menu's (kPadKeepsView), so the game gets it at once and the camera stays. When
    // that ends while the button is still down, the camera goes back and the button stays down: what the game makes of the release
    // is then a tap outside first person. Returns whether a button that had waited reaches the game now.
    template <class View>
    bool Apply(std::uint16_t& buttons, std::uint64_t now, View* view, bool keeps_view = false) {
        if (!(buttons & kPadStart)) {
            press_ = Press::Up;
            return false;
        }
        if (press_ == Press::Up && keeps_view) press_ = Press::Kept;
        if (press_ == Press::Up || (press_ == Press::Kept && !keeps_view)) {
            const bool down = press_ == Press::Kept;
            until_ = now + kWaitMs;
            const bool waits = view && view->DeferPadStart(until_);
            press_ = waits && !down ? Press::Waiting : Press::Forwarded;
        }
        if (press_ == Press::Waiting) {
            if (now >= until_) press_ = Press::Dropped;
            else if (view->PadStartReleased(until_)) {
                press_ = Press::Forwarded;
                return true;
            }
        }
        if (press_ == Press::Waiting || press_ == Press::Dropped) buttons &= static_cast<std::uint16_t>(~kPadStart);
        return false;
    }

private:
    enum class Press { Up, Waiting, Forwarded, Dropped, Kept };
    Press press_ = Press::Up;
    std::uint64_t until_ = 0;
};

}  // namespace core
