// A weapon that the hand throws and that comes back by itself: whether it is away, and the moment it is back. The game's word is one
// flag that stands for the whole flight. Nothing here may keep the hand waiting for good, so a word that does not come, or one that
// stands longer than any flight, counts as a weapon in the hand.
#pragma once

#include <cstdint>
#include <optional>

namespace core {

class FlyingWeapon {
public:
    enum class Where : std::uint8_t { Hand, Away, Back };
    // GUESS until a trial has timed one: no flight is this long. Past it the hand is free again, whatever the game says.
    static constexpr std::uint64_t kMostMs = 10'000;
    // How long it counts as just back. A single late look or a lost sample must not swallow the pulse.
    static constexpr std::uint64_t kBackMs = 150;

    // Once per look at the game. `flying`: its word, or nothing when that could not be read.
    Where Follow(std::uint64_t now, std::optional<bool> flying) {
        if (flying != true) {
            const bool returned = flying && left_ && !given_up_;
            if (returned) back_ = now, last_ms_ = now - *left_, ++returns_;
            left_.reset();
            given_up_ = false;
        } else if (!left_ || now < *left_) {
            left_ = now;
            back_.reset();
            ++flights_;
        } else if (now - *left_ >= kMostMs) given_up_ = true;
        if (left_ && !given_up_) return Where::Away;
        return back_ && now >= *back_ && now - *back_ < kBackMs ? Where::Back : Where::Hand;
    }

    unsigned flights() const { return flights_; }
    unsigned returns() const { return returns_; }
    std::uint64_t last_ms() const { return last_ms_; }  // of the last one that came back
    bool given_up() const { return given_up_; }

private:
    std::optional<std::uint64_t> left_, back_;
    bool given_up_ = false;
    unsigned flights_ = 0, returns_ = 0;
    std::uint64_t last_ms_ = 0;
};

}  // namespace core
