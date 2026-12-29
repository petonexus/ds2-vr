// Show short gesture tips for the item in hand. Display one tip at
// a time, a new one every 5 s, low at the left. Show a tip until the player has learned it, which is
// when its gesture has worked three times, and comes back when he has not used it for long. The VR menu has Never and Always as well, makes
// the tips large and starts them all again.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "core/panel_place.h"
#include "core/subtitles.h"
#include "core/tip_memory.h"
#include "core/ui_language.h"
#include "core/wheel_tutorial.h"

namespace core {

enum class Taken : unsigned { Map, Gun, LadderTool, Grenade, Board, Motorcycle, Truck, Climb, Rope, Cargo, Spray, Count };

struct Lesson {
    enum class When : std::uint8_t { Always, ByHand, ByButton };  // the last two hang on a setting: a reload, or a grenade, by hand or not
    Taken taken;
    When when;
    std::string_view art;       // core/gesture_art.h
    const char *how, *what;     // what the hands do, and what comes of it
    const char *how_pt, *what_pt;

    const char* How(UiLanguage language) const { return UiText(language, how, how_pt); }
    const char* What(UiLanguage language) const { return UiText(language, what, what_pt); }
};
std::span<const Lesson> Lessons();              // those of one thing stand together
std::span<const Lesson> LessonsOf(Taken what);

struct Taking {
    Taken what;
    bool by_hand = false;
};

std::uint32_t LessonBit(Taken what, std::string_view art);  // its bit in a TipMemory and in Deeds, by its place among Lessons()

// What his hands do of all that the tips say: what goes on now, and what has worked since they were last read.
struct Deeds {
    std::uint32_t doing = 0, did = 0;
};

// When one of them counts as a gesture that worked. What goes on has to last a moment: a hand that only passes there teaches nothing.
class TipLearning {
public:
    static constexpr std::uint64_t kHoldMs = 400, kAgainMs = 3000;  // begun again sooner than that, it is still the same time
    std::uint32_t Follow(const Deeds& deeds, std::uint64_t now);

private:
    struct Sign {
        std::uint64_t since = 0;            // without a gap
        std::optional<std::uint64_t> last;  // when he did it last
        bool over = false;                  // this time has counted
    };
    std::array<Sign, TipMemory::kRoom> signs_{};
    std::uint32_t before_ = 0;
};

enum class TipsWhen : unsigned { Never, UntilLearned, Always };  // the values of FitKey::TipsWhen

class Tutorial {
public:
    static constexpr std::uint64_t kShowMs = 5000;   // each tip
    static constexpr std::uint64_t kDoneMs = 800;    // what is left of it once he has done what it says
    static constexpr std::uint64_t kAwayMs = 10000;  // out of his hands for less than that, it is still the same time

    // The tip to show, if any. `has`: the thing that he has now. `room`: whether a tip could be seen now; without it the tip waits, and so
    // does the next one. `worked`: the gestures that TipLearning has just counted, and `memory` has them already. `day`: since 1970.
    const Lesson* Follow(std::optional<Taking> has, bool room, std::uint32_t worked, TipsWhen when, const TipMemory& memory, unsigned day, std::uint64_t now);

private:
    const Lesson* Next(Taking has, TipsWhen when, const TipMemory& memory, unsigned day);

    static constexpr std::size_t kThings = static_cast<std::size_t>(Taken::Count);
    std::array<std::uint64_t, kThings> had_{};   // when he had each last
    std::array<std::size_t, kThings> turn_{};    // the tip that comes next for each: a short time goes on where the last one ended
    std::optional<Taken> taking_;                // the thing whose tips run
    const Lesson* tip_ = nullptr;
    bool due_ = false;                           // the next one is chosen only when it can be seen, so none goes by unread
    std::size_t left_ = 0;                       // tips that have not had their turn this time
    std::uint64_t shown_ = 0, last_ = 0;         // ms of this tip, and when Follow was last called
    bool on_view_ = false;
    unsigned tried_ = 0;                         // how many gestures his file had at the last call
};

// The card in the lower left corner of the flat screen, where the game's map writes nothing.
PanelPlane TipOn(const PanelPlane& screen, bool compact, float aspect);

// The same card in the world, low at the left of the view. It turns with the head as the subtitles do: late, and not at all for a glance.
class TipPlace {
public:
    static constexpr float kAway = 1.5f, kLeft = 20, kBelow = 25;  // metres, and degrees to its middle
    PanelPlane Follow(const EyePair& eyes, bool compact, float aspect, std::uint64_t now);
    void Restart() { place_.Restart(); }

private:
    SubtitlePlace place_{kAway, kBelow};
};

struct TipCard {
    WheelTutorial wheel;
    Tutorial tutorial;
    TipLearning learning;
    TipPlace place;
    const Lesson *shown = nullptr, *said = nullptr;  // on view, and the last one that the log has
    PanelPlane plane{};
};

}  // namespace core
