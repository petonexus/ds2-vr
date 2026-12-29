// The tap of the game's button that puts away what is out: for a hand that has taken an edge with something else in it, and for
// a hand grenade that was the last one. The same button takes a weapon out, so it is pressed only while the game says that one
// is out, and again only after the time that the game needs to put it away.
#pragma once

#include <cstdint>

namespace core {

class PutAway {
public:
    static constexpr std::uint64_t kPressMs = 120, kAgainMs = 1800;
    static constexpr int kTaps = 3;  // a game that refuses that often has its reason

    // Once per frame. True while the button is to be held.
    bool Step(std::uint64_t now, bool wanted) {
        if (!wanted) {
            *this = {};
            return false;
        }
        if (!taps_ || now < since_ || (now - since_ >= kAgainMs && taps_ < kTaps)) since_ = now, ++taps_;
        return now - since_ < kPressMs;
    }

private:
    std::uint64_t since_ = 0;
    int taps_ = 0;
};

}  // namespace core
