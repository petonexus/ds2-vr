// Which picture the player's room has: the player's eyes at its places, or the flat screen, as before. The player chooses it with a
// setting of the VR panel (core::FitKey::RoomEyes), which opens over both pictures, so a change counts at once, also in the room.
//
// The flat screen always works there, so it is what is left when something is missing. In a headset session of 2026-12-25 first
// person began over a room that the game was still giving back after its terminal. For the twenty seconds that it stayed on, the
// game marked nothing and nothing could be chosen, and the marks were back a second after it had gone. So:
//
// - First person begins at a place only once the game has its marks there, in its own picture. The same after each menu.
// - Marks that go and stay away give the flat screen the place until they are back, and first person then gets one more try.
// - A second time soon after, or without the room's interface, the flat screen has the place until the next one begins, or until
//   the player turns the setting off and on.
//
// The game takes the marks away by itself while somebody speaks there, so they may be gone for longer then.
//
// The mod's own panel is no reason. In a session of 2026-12-26 it took the room's interface away as it opened, and 1.5 s later the
// flat screen had the place for good, with all eight marks still there. The interface now stays under it (ds2/forced_view.cpp).
#pragma once

#include <cstdint>
#include <optional>

namespace ds2 {

class RoomWay {
public:
    static constexpr std::uint64_t kCoveredMs = 1500;
    static constexpr int kCoveredFrames = 30;  // a game that stands still covers nothing
    static constexpr std::uint64_t kLostMs = 2500;     // the game itself waits for a second after somebody spoke
    static constexpr std::uint64_t kHeldMs = 20'000;   // however long somebody speaks
    static constexpr std::uint64_t kNoMarksMs = 4000;  // at a place where nobody has seen a mark yet: it may have none
    static constexpr std::uint64_t kAgainMs = 30'000;  // so soon after the last time it is no accident

    struct Frame {
        bool wanted = false;   // the player's setting
        bool in_room = false;  // the game's own state for the room, also under a menu there
        bool free = false;     // and neither a menu nor a scene lies over it
        std::optional<std::uint8_t> place;  // where the game waits for a choice
        bool shown = false;    // first person is on at that place
        bool covered = false;  // and without the room's interface
        std::optional<std::uint8_t> marks;  // how many the game shows there, empty when that cannot be read
        bool held = false;     // somebody speaks there, or waits to
        bool acting = false;   // a choice is playing out at this same place
        std::uint64_t now = 0;
    };

    // Once per frame of the game. True while the places are seen through the player's eyes.
    bool Follow(const Frame& frame) {
        if (!frame.wanted || !frame.in_room) return *this = {}, false;
        if (without_ && frame.place && frame.place != without_) without_.reset();
        if (!frame.free || !frame.place || frame.place != place_) open_ = false, waits_.reset();
        place_ = frame.place;
        if (without_ || !frame.place) return !without_;
        if (!frame.free) return false;
        // The animation owns the hands. It can keep an open place, never open one or count its
        // missing prompts as a fault. Check the native marks again as soon as control returns.
        if (frame.acting) {
            since_.reset(), gone_.reset();
            return open_ && frame.shown;
        }
        const auto bit = 1u << (*frame.place & 31);
        if (frame.marks && *frame.marks) marked_ |= bit;
        const bool marked = frame.marks && marked_ & bit, none = marked && !*frame.marks;
        if (!open_) {
            since_.reset(), gone_.reset();
            if (frame.held || !waits_) waits_ = frame.now;
            return open_ = marked ? !none : frame.now >= *waits_ + kNoMarksMs;
        }
        if (!frame.covered) since_.reset();
        else {
            if (!since_) since_ = frame.now, frames_ = 0;
            if (++frames_ > kCoveredFrames && frame.now >= *since_ + kCoveredMs) return Lose(frame, true);
        }
        if (!none || !frame.shown) gone_.reset();
        else {
            if (!gone_) gone_ = quiet_ = frame.now, missing_ = 0;
            if (frame.held) quiet_ = frame.now;
            if (++missing_ > kCoveredFrames && (frame.now >= quiet_ + kLostMs || frame.now >= *gone_ + kHeldMs)) return Lose(frame, false);
        }
        return true;
    }
    // Why the flat screen has the room although first person is wanted there, or nothing.
    const char* flat() const {
        return without_          ? "the room's marks or its interface did not stay in first person"
               : place_ && !open_ ? "the room's marks are not there yet"
                                  : "";
    }
    // How often first person has given a place back since the room began or the setting was turned on.
    int losses() const { return losses_; }

private:
    bool Lose(const Frame& frame, bool for_good) {
        if (for_good || (lost_ == frame.place && frame.now < lost_at_ + kAgainMs)) without_ = frame.place;
        lost_ = frame.place, lost_at_ = frame.now;
        ++losses_;
        waits_.reset();
        return open_ = false;
    }

    std::optional<std::uint8_t> place_, without_, lost_;  // of the last frame, the one that the flat screen keeps, the last one lost
    std::optional<std::uint64_t> since_, waits_, gone_;   // covered, on the flat screen without marks, in first person without marks
    std::uint64_t quiet_ = 0, lost_at_ = 0;
    unsigned marked_ = 1;  // the places that have marks, by bit. The first one always has.
    int frames_ = 0, missing_ = 0, losses_ = 0;
    bool open_ = false;
};

}  // namespace ds2
