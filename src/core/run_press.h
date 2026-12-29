// Keeps the game's own run up while the arms run, with the button of the left stick's click, and ends it when they stop.
//
//   - The game takes that button in one of two ways, by an option of its own: one press begins the run and the next one ends
//     it, or the run lasts while the button is down. So this presses briefly and looks at what the game does. A run that ends
//     twice as soon as the button is let go is of the second kind, and from then on the button stays down.
//   - What the game says decides everything. It has its own limits, as the stamina, and is asked again only now and then while
//     it refuses. While it says nothing, nothing is pressed.
//   - Only a run that the arms began ends with them. One press of the player's own takes over until the arms rest.
//   - With some equipment a press during the run is a boost. The run then ends with the stick at rest for a moment.
#pragma once

#include <cstdint>
#include <optional>

namespace core {

struct RunWord {
    bool running = false;
    bool boosts = false;  // a press now would boost the run and not end it
    bool crouched = false;  // the stance the game has the player in, not how low the animation leans
};

class RunPress {
public:
    static constexpr std::uint64_t kLeastMs = 80, kMostMs = 300;  // of one press: the game's other use of it begins at 400
    static constexpr std::uint64_t kAnswerMs = 700, kAgainMs = 1000;  // for its answer, and between two requests it refuses
    static constexpr std::uint64_t kDropMs = 250;                     // a run that needs the button ends this soon after it
    static constexpr std::uint64_t kStillMs = 200;
    static constexpr unsigned kDrops = 2, kEnds = 2;

    struct Out {
        bool press = false;  // the button is down
        bool still = false;  // the stick is taken to be at rest
    };

    // Once per frame. `arms` is whether they run, `pushed` whether the left stick asks to go somewhere, `click` the player's own
    // press of it, and `game` what the game says now, or nothing.
    Out Follow(std::uint64_t now, bool arms, bool pushed, bool click, const std::optional<RunWord>& game);
    bool ours() const { return ours_; }

private:
    enum class Doing { Nothing, Beginning, Ending, Resting };
    Out Begin(Doing what, std::uint64_t now);
    Out Let(std::uint64_t now, std::uint64_t wait);

    Doing doing_ = Doing::Nothing;
    bool ours_ = false, theirs_ = false, clicked_ = false, running_ = false;
    bool holds_ = false;  // the run lasts while the button is down
    unsigned drops_ = 0, ends_ = 0;
    std::uint64_t last_ = 0, since_ = 0, next_ = 0;
    std::optional<std::uint64_t> let_go_;  // when the button that began the run came up, until that has told which kind it is
};

}  // namespace core
