// The board's turbo by his knees: on while he crouches as he drives, off as he stands up. It is the game's own, on the click of the
// left stick, and this presses that button for him.
//
// He asked for it on 26 December 2026. In his rides of the evening before (S008) he crouched twelve times, for 0.8 to
// 4.4 seconds and always with the trigger down. His eyes went from 1.50 to 1.65 m down to 1.09 to 1.31. The line below hears those
// twelve and nothing else, whether he is taken to stand at 1.60 or at 1.63 m.
//
//   - The game takes the button in one of two ways, by an option of its own: a press turns the turbo on and the next one turns it
//     off, or it lasts while the button is down.
//   - What the game says decides. It has limits of its own, as the battery, and ends the turbo itself as the trigger goes up. It is
//     asked again only a few times in one crouch.
//   - Standing up also ends a turbo that he began by the stick. Without a crouch the stick alone has the say.
//   - A click of his own while he crouches is his: nothing more is pressed before the next change.
//   - The game's word may miss a frame. Then nothing new is pressed, and what he asked for, his own click and the tries that are left stay
//     as they were. A panel or a menu lets go of the button and keeps them too. Only the end of the ride forgets them.
#pragma once

#include <cstdint>
#include <optional>

#include "core/head_down.h"

namespace core {

struct BoostWord {
    bool on = false;      // the turbo is on
    bool toggles = true;  // the game's option: a press is a switch, and not a button to hold
    bool operator==(const BoostWord&) const = default;
};

class BoardBoost {
public:
    static constexpr float kKnees = .20f;  // metres of the head below where it stands. It is up again 10 cm above that
    static constexpr std::uint64_t kTapMs = 100, kAnswerMs = 400;  // of one press, and from its start for the game's answer
    static constexpr unsigned kTries = 3;                          // for one change

    BoardBoost() { knees_.SetDepth(kKnees); }

    // Once per frame. `height` is that of the head over where it stands, `drives` whether the trigger that drives is down, `click`
    // his own press of the stick, `game` what the game says now, `rides` whether he is on the board, and `his` whether the controls are
    // the ride's, with no menu over it. True while the button is to be down.
    bool Follow(std::uint64_t now, std::optional<float> height, bool drives, bool click, const std::optional<BoostWord>& game, bool rides, bool his) {
        const bool crouched = knees_.Follow(height);
        if (!rides || now < last_) {
            wants_ = theirs_ = false;
            left_ = 0;
            next_ = 0;
        }
        if (!rides || !his || now < last_) down_ = false, until_ = 0;
        last_ = now;
        if (!rides || !his) return false;
        const bool wants = crouched && drives;
        if (wants != wants_) {
            wants_ = wants;
            theirs_ = false;
            left_ = wants || !crouched ? kTries : 0;  // the trigger's way up ends the turbo by itself
        }
        if (click) theirs_ = true, left_ = 0;
        if (game) toggles_ = game->toggles;
        down_ = (game || down_) && (toggles_ ? now < until_ : wants_ && !theirs_);  // with no word only what is down already goes on
        if (!game || !toggles_ || down_ || now < next_) return down_;
        if (game->on == wants_) {
            if (!wants_) left_ = 0;  // it has ended, and one that he begins after this is his
            return false;
        }
        if (!left_) return false;
        --left_;
        until_ = now + kTapMs;
        next_ = now + kAnswerMs;
        return down_ = true;
    }
    bool crouches() const { return wants_; }

private:
    HeadDown knees_;
    bool wants_ = false, theirs_ = false;
    bool down_ = false, toggles_ = true;  // the button, and the game's option by its last word
    unsigned left_ = 0;
    std::uint64_t last_ = 0, until_ = 0, next_ = 0;
};

}  // namespace core
