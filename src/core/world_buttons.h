// The buttons of the controllers in the world on foot, where the left thumb walks and the right one is free. A menu keeps the
// Xbox layout. A button held while the one turns into the other is not pressed again until it is let go, so a press made for
// the world never confirms a menu.
//
//   - Right A is the game's Y as a tap: at most `kTapMs` of it, so a thumb that rests on it neither opens the cargo menu nor
//     takes the backpack off.
//   - Right B is B, the right stick's click is A, and left X is X.
//   - Left Y let go before `kTapMs` draws the weapon or puts it away: a press of the game's D-pad right for `kPulseMs`. Let go
//     between `kTapMs` and `kHoldMs` it does nothing, so a hold of the backpack that ends early draws nothing. Held `kHoldMs`
//     or longer it is the game's Y, held, for the backpack.
//   - The right hand brought to the right side of the head is a short press of the scanner's button.
#pragma once

#include <cstdint>
#include <optional>

#include "core/pad_lease.h"

namespace core {

inline constexpr std::uint64_t kTapMs = 400, kHoldMs = 500, kPulseMs = 150;
inline constexpr std::uint16_t kScanButton = kPadLeftShoulder;  // the game's scanner on a gamepad

class WorldButtons {
public:
    // Cancel pending actions of missing bindings, and ignore buttons held on reconnection.
    void Controllers(std::uint16_t active, bool right_hand);
    // Cancel gestures and consume held buttons when a native selector changes the meaning of a press.
    void Enter(bool world, const PadKeys& keys);
    // Once per frame, after the world's own changes. `keys` holds the controllers' buttons under their Xbox names; `scan` is
    // whether the right hand just came to the right side of the head.
    void Apply(std::uint64_t now, bool world, bool scan, PadKeys& keys);
    void CancelScan(PadKeys& keys) {
        scan_until_ = 0;
        keys.buttons &= static_cast<std::uint16_t>(~kScanButton);
    }
    bool world() const { return world_; }  // the meanings above hold now

private:
    bool world_ = false;
    std::uint16_t seen_ = 0, missing_ = 0;  // face buttons of known controllers and of those temporarily absent
    std::uint16_t latched_ = 0;  // held when the world and the menu changed places, and ignored until let go
    std::optional<std::uint64_t> a_since_, y_since_;
    std::uint64_t draw_until_ = 0, scan_until_ = 0;
};

}  // namespace core
