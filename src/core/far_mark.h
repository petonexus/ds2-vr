// The trigger while he looks far from the wheel: it puts the game's own mark on what is in the middle, and the circle stays open.
#pragma once

#include <cstdint>
#include <optional>
#include <utility>

#include "core/pad_lease.h"
#include "core/wheel_action.h"

namespace core {

// What a press of X would do now. None: nothing is known of a mark, or something else shares the button. Refused: the game would mark, but
// not what is in the middle, such as the sky.
enum class MarkOffer : std::uint8_t { None, Refused, Ready };

class FarMark {
public:
    static constexpr std::uint64_t kRestMs = 200;
    static constexpr std::uint64_t kShowMs = 5000;  // the game hides its marks in the mod's view: long enough to find his own again
    // The game marks as the button goes down, and takes one held for 400 ms for another command.
    static constexpr ActionPress kPress{kPadX, 150};

    // Once per frame, before FarView takes the other controls. `open`: the circle stands there from the wheel. `trigger`: the right one is
    // down; none while its binding is not there. True once for a pull that marks.
    bool Follow(std::uint64_t now, bool open, std::optional<bool> trigger, MarkOffer offer) {
        refused_ = false;
        if (open) shown_until_.reset();
        else if (std::exchange(marked_, false)) shown_until_ = now + kShowMs;
        const bool down = trigger.value_or(true);  // it has to be seen released
        const bool pulled = trigger == true && !down_;
        const bool rested = since_ && now - *since_ >= kRestMs;
        down_ = down;
        if (!open || down) since_.reset();
        else if (!since_) since_ = now;
        if (!down) holds_ = false;
        if (!open || !pulled || offer == MarkOffer::None) return false;
        holds_ = true;
        refused_ = offer == MarkOffer::Refused;
        const bool marks = rested && !refused_;
        marked_ |= marks;
        return marks;
    }
    // This pull is the mark's until the trigger is let go, also when something else closes the circle meanwhile: it closes nothing and
    // presses nothing else.
    bool holds() const { return holds_; }
    bool refused() const { return refused_; }  // in the frame of the pull
    // The circle that marked has just closed: the game's marks show over the view, as with the hand at the ear.
    bool shows(std::uint64_t now) const { return shown_until_ && now < *shown_until_; }

private:
    std::optional<std::uint64_t> since_;  // since when it is released with the circle open
    std::optional<std::uint64_t> shown_until_;
    bool down_ = true, holds_ = false, refused_ = false, marked_ = false;
};

}  // namespace core
