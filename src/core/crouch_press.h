// Presses the game's crouch button when the player's head goes down in the room or comes up again, and only then. The
// button toggles the game's crouch (run S013, 016: a tap crouches, a second tap stands, a hold is one tap).
//
//   - The game's own crouch comes from the game, and its word trails the game by about half a second. So after a press
//     the game is taken to have followed it for `kWaitMs`, and only then is its word trusted again. A head that changes
//     its mind meanwhile is pressed for at once. While the game has said nothing, nothing is pressed.
//   - The head stands only a crouch that the head made. A crouch of the stick stays when a head that ducked comes up. A
//     press of the stick is followed like one of the head's, so the game's late word after it is not taken for the truth.
//   - It is called only while the game takes the head. An edge that came while it did not is seen when it does again.
//   - If the game has not followed after `kWaitMs`, the button is pressed once more. Then this gives up, until the next
//     edge.
//   - Between two presses the button is up for a frame at least, or the game would see one long press.
#pragma once

#include <cstdint>
#include <optional>
#include <utility>

namespace core {

class CrouchPress {
public:
    static constexpr std::uint64_t kHoldMs = 150, kWaitMs = 1200;
    static constexpr int kPresses = 2;

    // Once per frame. `down` is whether the head is down (core::HeadDown), `crouched` whether the game has the player
    // crouched, or empty when it has not said, and `stick` whether the stick pressed the button in this frame and not in
    // the last. True while the button should be down.
    bool Follow(bool down, std::optional<bool> crouched, std::uint64_t now, bool stick = false) {
        if (stick) {  // the stick toggled the game: its crouch is not the head's
            if (const auto was = now < settled_ ? std::optional(following_) : crouched) {
                following_ = !*was;
                settled_ = now + kWaitMs;
            }
            ours_ = false;
        }
        if (down != down_) {  // an edge: the head went down or came up
            down_ = down;
            left_ = down || ours_ ? kPresses : 0;
            ours_ = false;
            due_ = now + kWaitMs;
        }
        if (stick) left_ = 0;  // a manual edge supersedes even a simultaneous head edge or an outstanding retry
        const bool was = std::exchange(pressing_, false);
        if (now < held_until_) return pressing_ = true;
        if (was || !left_) return false;
        if (now < settled_) {  // the game follows the last press: what it says is still the old crouch
            if (following_ == down_) return false;
        } else if (!crouched) {
            if (now >= due_) left_ = 0;  // it never said
            return false;
        } else if (*crouched == down_) {  // the game is as the head wants it, or has followed
            left_ = 0;
            return false;
        }
        --left_;
        ours_ = following_ = down_;
        held_until_ = now + kHoldMs;
        settled_ = now + kWaitMs;
        return pressing_ = true;
    }

private:
    bool down_ = false, pressing_ = false;
    bool ours_ = false;       // the game crouches because the head pressed for it
    bool following_ = false;  // what the game is taken to be while it follows the last press
    int left_ = 0;            // presses that may still be made for the last edge
    std::uint64_t held_until_ = 0, settled_ = 0, due_ = 0;
};

}  // namespace core
