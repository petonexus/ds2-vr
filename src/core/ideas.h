// The gestures and signs that he chose on 24 and 25 December 2026, each with a number of its own, `game set idea.map 0`: so one that fails can
// be turned off by itself while the game runs. Then the mod does what it did before that idea. Every opening starts them as the second column
// says: 0 for one that has not passed in the simulator. What his headset has judged good is simply on. Only one that it still has to judge has
// a row in the VR menu's group "New" (kRow), with its words in ds2/panel_copy.cpp (IdeaWords). Without any row there is no such group.
//
// Those that move his cargo, throw, strike or press by themselves have a number with their own code: prompts.pick, prompts.own, ladder.both,
// cargo.catch, cargo.strikes, punch.lend, boomerang.hand, cargo.vehicle, cargo.settle and like.thumb. The news at the watch are an option of
// his panel, "Watch buzzes".
#pragma once

#include <array>
#include <cstddef>

#include "core/menu_switch.h"

namespace core {

enum class Idea : std::size_t {
    Map, Ladder, Collect, Label, List, Guard, Goal, Touch, Beside, Mark, Boomerang,
    Raised, Side, Slap, FarHands, MapBoth, CargoWords, BodyStays, Sign, VehicleFire, Items, BoardJump, Spray, ThumbUp, LikeSign,
    CaseWrist, WalkOneEye, GoalPulse,
    Count
};

struct IdeaRow {
    const char* name;
    double starts;
    bool row = false;  // in the VR menu
    double on = 1;     // what On writes there
};
inline constexpr bool kRow = true;
inline constexpr double kArmsStart = 2;  // Shared with ds2/one_eye.cpp. Sleeve tearing was observed in one of seven checks.
inline constexpr std::array<IdeaRow, static_cast<std::size_t>(Idea::Count)> kIdeas{{
    {"idea.map", 1},             // closed hands move the game's map (#151)
    {"idea.ladder", 1, kRow},    // two hands choose the long or the short ladder (#153)
    {"idea.collect", 1},         // a low open hand collects while he walks (#150): no scene has shown it yet
    {"idea.label", 1},           // weight and condition beside the box before his eyes (#140)
    {"idea.list", 1},            // the list of his cargo behind his back (#148)
    {"idea.guard", 1},           // a blow on the guard is felt in the hands (#142, #144): no scene has an attacker
    {"idea.goal", 1},            // the way to the goal on the watch (#139)
    {"idea.touch", 1},           // a finger on the watch beside a flat screen (#137)
    {"idea.beside", 1},          // a case beside the motorcycle or the board (#146)
    {"idea.mark", 1},            // the trigger marks what is far away (#154)
    {"idea.boomerang", 1},       // it has a place of its own in the wheel (#143)
    {"idea.raised", 1},          // what he reads at the wrist stays until he lowers it (#139)
    {"idea.side", 1},            // the list of his cargo opens on the right side of the back too (#148)
    {"idea.slap", 1},            // the other hand slaps a gun from the cargo, and it is readied (#148)
    {"idea.farhands", 1},        // both open hands moved forward twice before the eyes look far (#154)
    {"idea.mapboth", 1},         // both closed hands move, turn and zoom the map at once (#151). Off, they only zoom
    {"idea.cargowords", 1},      // the scanner's words over each piece of cargo
    {"idea.bodystays", 1},       // after a death his body stays in sight until he is in it
    {"idea.sign", 1},            // the game's signs in the wheel (#184)
    {"idea.vehiclefire", 0},     // the right stick held down fires what a vehicle carries (#185): no scene has an armed one
    {"idea.items", 1, kRow},     // the spray and the other things that he carries, in the tools of the wheel
    {"idea.boardjump", 1},       // knees and both arms up are a jump of the board (#153): it jumped in his headset on 25 December
    {"idea.spray", 1},           // Grip holds the spray, the trigger sprays, and where it points chooses himself or ahead: never seen
    {"idea.thumbup", 1},         // the character's own thumb goes up with his for a like: never seen
    {"idea.likesign", 1},        // a small thumb rises from the hand whose like the game took: never seen
    {"idea.casewrist", 1},       // the most worn case above the left watch while the spray is in the right hand
    {"own.arms", kArmsStart, kRow, 2},  // a walk with the arms in view keeps one eye (ds2/one_eye.h). Never 1 from here: a punch is not clean with one eye (SEEN, S020)
    {"idea.goal_pulse", 0},      // a quiet tap as the extended left controller points at the current mission goal
}};

class Ideas {
public:
    // Without a host, as in the tests, all are on.
    static bool On(Idea idea) { return switches_[static_cast<std::size_t>(idea)].On(); }
    static void Turn(Idea idea, bool on) { switches_[static_cast<std::size_t>(idea)].Turn(on, kIdeas[static_cast<std::size_t>(idea)].on); }
    // `value` gives the live number of a name, from the row's own start.
    template <typename Value>
    static void Hear(Value value) {
        for (std::size_t i = 0; i < kIdeas.size(); ++i) switches_[i] = value(kIdeas[i].name, kIdeas[i].starts);
    }

private:
    static inline std::array<MenuSwitch, kIdeas.size()> switches_{};
};

}  // namespace core
