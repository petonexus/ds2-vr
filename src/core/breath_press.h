// The game's button for the breath, the right shoulder. It is the crouch's too: let go within half a second it changes the
// stance (0xE86240), and held for more than 0.4 s it holds the breath, with the player down for as long (0x10DEB00, 0xFB5170).
//
//   - A press lasts at least `kLeastMs`, so a hand that opens at once is never a crouch.
//   - The game leaves the player crouched when the breath ends. One who stood before stands again by a tap, once the game has
//     let go of the breath. One whose head is down, who crouched before, or whose stance is not known stays as he is.
#pragma once

#include <cstdint>
#include <optional>

namespace core {

class BreathPress {
public:
    static constexpr std::uint64_t kLeastMs = 650, kRestMs = 200, kTapMs = 120, kAnswerMs = 900;

    // Once per frame. `hold` is whether the breath is to be held, `crouched` the game's own stance if it says one, `down`
    // whether the player's head is down in the room, and `allowed` whether the button may be pressed at all now.
    // True while the button should be down.
    bool Follow(bool hold, std::optional<bool> crouched, bool down, bool allowed, std::uint64_t now) {
        if (!allowed || now < since_) {
            doing_ = Doing::Nothing;
            stood_ = false;
            since_ = now;
            return false;
        }
        const auto passed = now - since_;
        switch (doing_) {
        case Doing::Nothing:
            if (!hold) break;
            // Right after the tap the game's word is still the old one.
            stood_ = !down && ((crouched && !*crouched) || (stood_ && passed <= kAnswerMs));
            Do(Doing::Holding, now);
            break;
        case Doing::Holding:
            if (hold || passed < kLeastMs) break;
            stood_ = stood_ && !down;
            Do(stood_ ? Doing::Resting : Doing::Nothing, now);
            break;
        case Doing::Resting:  // the button is up for a moment, or the tap would be the end of the same press
            if (hold) {
                Do(Doing::Holding, now);
            } else if (down || passed > kAnswerMs) {
                stood_ = false;
                Do(Doing::Nothing, now);
            } else if (passed >= kRestMs && crouched && *crouched) {
                Do(Doing::Tapping, now);
            }
            break;
        case Doing::Tapping:
            if (passed >= kTapMs) Do(Doing::Nothing, now);
            break;
        }
        return doing_ == Doing::Holding || doing_ == Doing::Tapping;
    }
    bool busy() const { return doing_ != Doing::Nothing; }

private:
    enum class Doing { Nothing, Holding, Resting, Tapping };
    void Do(Doing what, std::uint64_t now) {
        doing_ = what;
        since_ = now;
    }
    Doing doing_ = Doing::Nothing;
    bool stood_ = false;
    std::uint64_t since_ = 0;
};

}  // namespace core
