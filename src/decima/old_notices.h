#pragma once

#include <cstdint>

namespace decima {

// The game writes its notices at the side one after the other, about three seconds each. First person hides them and they stand still, so
// they wait in line from the whole time that he played. After a death or a faint the black part ends only once the line is empty: nine of
// them held it for 28 s. So at the moment he goes down the line is emptied the way the game empties it itself: they count as begun and over,
// and stay in the list that he can open later. Urgent ones wait on, as the game has it. Some tell another part of the game that they are
// shown, in the same step in which the game marks them as begun: those are given up only once they have begun, so nothing misses its word.
// What comes after that moment runs as the game wants.
class OldNotices {
public:
    // Called again and again, on one thread. How many it gave up now.
    int Follow(std::uintptr_t image);

private:
    bool stood_ = false;        // when last looked at, so the next fall empties the line
    std::uint32_t before_ = 0;  // the number of the first notice after the fall, while some from before it have yet to tell
};

}  // namespace decima
