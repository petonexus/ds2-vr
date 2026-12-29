// What the Actions tab of the wheel does. Some of it is the mod's own. The rest is a press of the game's own button, for as long as
// the game wants it, so that the game decides as ever whether it may be. An action whose way into the game is not confirmed has no
// press here, and with that no row in the wheel.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "core/pad_lease.h"

namespace core {

enum class WheelAction : std::uint8_t { None, LookFar, Photo, CallOut, Mark, SensorLight, Rest, FloatingCarrier, Sign, Count };

struct ActionPress {
    static constexpr std::uint16_t kLongest = 3000;  // of any press: a wrong number here never holds a button for good
    std::uint16_t buttons = 0;
    std::uint16_t ms = 0;
    constexpr bool confirmed() const { return buttons && ms && ms <= kLongest; }
};

// Each with the run or the code that proves it. Without that it stays empty.
constexpr ActionPress PressOf(WheelAction action) {
    switch (action) {
    // A short press of View is a shout (run S031, 003). In the game's table of binds (run S023, 001) the like, 167,
    // has no button of its own and follows the call, 166: the game chooses, so there is one tile for both.
    case WheelAction::CallOut: return {kPadBack, 120};
    // X on foot (169 and 198), which is also "use": it could do something else than the tile says.
    case WheelAction::Mark:
    case WheelAction::Rest: return {};
    // B and A (242 and 243), but in another category of binds than on foot.
    case WheelAction::FloatingCarrier: return {};
    default: return {};
    }
}
// It chooses nothing yet: the wheel stays open on the tab of that action. The session says whether the signs work now, so here they
// never do.
constexpr bool OpensTab(WheelAction action) { return action == WheelAction::Sign; }
// The mod does these itself.
constexpr bool OwnAction(WheelAction action) { return action == WheelAction::LookFar || action == WheelAction::Photo; }
constexpr bool Works(WheelAction action) { return OwnAction(action) || PressOf(action).confirmed(); }

// Holds the button of a chosen action for its time, and never longer.
class ActionHold {
public:
    void Begin(ActionPress press) {
        if (press.confirmed()) press_ = press, until_ = 0;
    }
    // The buttons to hold now. Once per frame, only while the game may have them: the caller forgets the press otherwise.
    std::uint16_t Buttons(std::uint64_t now) {
        if (!press_.buttons) return 0;
        if (!until_) until_ = now + press_.ms;
        if (now >= until_) press_ = {};
        return press_.buttons;
    }

private:
    ActionPress press_{};
    std::uint64_t until_ = 0;
};

}  // namespace core
