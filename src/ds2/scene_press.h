// The menu button in a scene: that it alone pauses it, and what came of each press, for the log.
#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>

#include "core/live.h"
#include "core/sure_press.h"

namespace ds2 {

// One press at a time, from the hand to the game's pause. Seven presses of his in a scene opened nothing on 26 December 2026, and no log said
// where they had stopped.
class ScenePress {
public:
    static constexpr std::uint64_t kWaitMs = 3000;  // for the pause, from when the game was given the button
    static constexpr std::uint64_t kGiveMs = 500;   // for the game to be given it, from when the hand let go
    static constexpr std::uint64_t kRefusedMs = 300;  // without a pause, from when the game saw it let go, which is what opens one

    struct Button {
        bool down = false, lost = false;  // his, and whether the headset says nothing of it now
        bool given = false;               // what the game gets for it
        bool scene = false;               // whether it is a scene's
    };
    // Once for each frame of the headset.
    void Hand(const Button& button, std::uint64_t now);

    // What cannot be read is empty, and the line says so.
    struct Game {
        bool scene = false, paused = false;
        bool cutscene = false;          // and not only a moment that he acts in, where the button may be the game's menu
        std::optional<bool> menu_down;  // as the game's own functions have it
        std::optional<bool> offered;    // whether a part of the scene runs that can be skipped
    };
    // Once for each frame of the game. A line for each press that is over.
    std::optional<std::string> Follow(const Game& game, std::uint64_t now);
    // When the last press was refused: the game saw it, the scene had no part to skip, and no pause came. 0 for never.
    std::uint64_t refused_at() const { return refused_at_; }

private:
    struct Press {
        std::uint64_t began = 0, ended = 0, given = 0, read = 0, let_go = 0;  // 0: not yet. The last two as the game has it
        std::optional<bool> offered;                                          // up to when the game saw it let go, for it acts on that
        bool lost = false, blind = false;                                     // by the headset, and what the game saw is not known
        bool watch = false;                                                   // by a finger on the watch
        bool refused = false;
    };
    void Tell(const std::string& end);

    std::optional<Press> press_;
    std::deque<std::string> told_;
    core::KnownButton button_;
    std::uint64_t began_ = 0, refused_at_ = 0;
    bool down_ = false, given_ = false, paused_ = false, spoken_ = false;  // `spoken_`: the hand's press of now has its line
    std::optional<bool> menu_down_;
};

// With the mod: the back button no longer pauses a scene, and answers it as before. `scene.only_menu` 0 leaves the game as it is.
void StartScenePause(const live::Host& host);
void NoteSceneButton(const ScenePress::Button& button, std::uint64_t now);  // from the headset's thread
// On the game's thread, once per frame. `running`: he is in the headset. Writes what came of the presses to the log.
void SampleScenePause(const live::Host& host, bool running, bool scene, bool paused, bool cutscene, std::uint64_t now);
// As ScenePress::refused_at, from any thread. `scene.tell_no_pause` 0 leaves it at never.
std::uint64_t SceneRefusedPauseAt() noexcept;

}  // namespace ds2
