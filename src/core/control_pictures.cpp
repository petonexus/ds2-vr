#include "core/control_pictures.h"

#include <algorithm>
#include <array>
#include <iterator>

namespace core {
namespace {

struct Row {
    std::string_view control;                  // the first cell of a row of the table in docs/LIVE.md
    std::array<std::string_view, 3> names;     // core/gesture_art.h: one to three
};

constexpr Row kRows[] = {
    {"Left stick", {"LeftUp"}},
    {"Right stick", {"RightDown", "RightClick"}},
    {"Right A", {"A"}},
    {"Crystals", {"LowHand"}},
    {"Left X", {"X"}},
    {"Door, vehicle or terminal", {"XHand", "Door"}},
    {"Like a structure or cargo", {"ThumbUp"}},
    {"Left ear", {"EarGrip", "RightTrigger"}},
    {"Right ear", {"Scan"}},
    {"Left wrist", {"Wheel"}},
    {"Jump with the body", {"ArmsUp"}},
    {"Wheel of items", {"Wheel", "RightGrip"}},
    {"Ladder or anchor", {"LeftTrigger", "Plant"}},
    {"Length of a ladder", {"LadderApart"}},
    {"Ladder in both hands", {"LeftGrip", "RightGrip"}},
    {"Left hand on a ladder", {"LadderLeft"}},
    {"Backpack", {"Backpack"}},
    {"Pod on the chest", {"Pod", "LeftGrip", "RightGrip"}},
    {"Hold the breath", {"Breath"}},
    {"Look far", {"FarMark", "TwoPushes"}},
    {"Watch buzzes", {"Notice"}},
    {"Photo", {"Camera"}},
    {"Drink from the canteen", {"Drink"}},
    {"Left Y", {"Y"}},
    {"Triggers", {"LeftTrigger", "RightTrigger"}},
    {"Reload", {"Magazine"}},
    {"Left hand on the gun", {"HoldGun"}},
    {"Gun away", {"GunAway"}},
    {"Spray", {"Spray"}},
    {"Grenade", {"Grenade"}},
    {"Punch", {"Punch"}},
    {"Blow with a crate", {"ThrowBox"}},
    {"Guard", {"Guard"}},
    {"Dodge", {"Dodge"}},
    {"Losing your balance", {"OpenArms"}},
    {"Break free", {"Shake", "B"}},
    {"Right B", {"B"}},
    {"One grip", {"Stow", "ThrowBox"}},
    {"Both grips", {"LeftGrip", "RightGrip"}},
    {"Catch a piece", {"Catch"}},
    {"Cargo list", {"BackList"}},
    {"Arrange the load", {"ShoveLoad"}},
    {"Gun from the cargo", {"SlapGun", "Y"}},
    {"Box in the hand", {"BoxFace"}},
    {"Vehicle visor", {"EarGrip", "X"}},
    {"Pedals", {"LeftTrigger", "RightTrigger"}},
    {"Motorcycle handlebar", {"Handlebar"}},
    {"Truck lever", {"Lever"}},
    {"Coffin board", {"BoardJump", "Turbo"}},
    {"Cargo on the board", {"LeftGrip", "RightGrip", "A"}},
    {"Take a vehicle apart", {"BothClicks"}},
    {"Edge of a rock or a wall", {"Edge"}},
    {"Top of a ladder, rock ahead", {"LadderTop", "LeftGrip", "RightGrip"}},
    {"Climbing rope", {"RopeUp", "RopeDown"}},
    {"Menu button, short press", {"Menu", "Panel"}},
    {"Menu button, held about 1 s", {"Menu"}},
    {"Finger on the left wrist", {"WatchFinger"}},
};

}  // namespace

std::span<const std::string_view> PicturesOf(std::string_view control) {
    const auto row = std::ranges::find(kRows, control, &Row::control);
    if (row == std::end(kRows)) return {};
    return {row->names.begin(), std::ranges::find(row->names, std::string_view{})};
}

}  // namespace core
