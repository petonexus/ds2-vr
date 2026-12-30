// Our own pictures of the controllers' parts and of the mod's gestures, for the places where the game draws a pad's button.
//
//   - Every picture is a square, since the game gives each icon in a line of text the same width. It has to be read at about 35
//     pixels a side: that is how large such an icon is in an eye of the headset (run S012, trial 005).
//   - White is the controller, amber is what the hand does, dark is a letter. A dark rim around it all keeps it readable on snow.
//     A held button has a ring around it, as in the game. Beside a gesture the ring is around the button alone.
//   - They are drawn from the short texts in control_art.cpp, by us, with no font and nobody else's picture. art_shapes.h reads them.
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "core/ui_language.h"

namespace core {

struct ControlMap;
enum class ControlSlot : std::uint8_t {
    Menu, Sprint, Jump, Confirm, Back, Interact, Weapon, Aim, Fire, GripLeft, GripRight, Move, Turn
};
// A short cap for a compact prompt or a full label for the guide. Both include the side on Index.
const char* ControlLabel(const ControlMap& map, ControlSlot slot, UiLanguage language, bool compact = false);

enum class ControlArt : std::uint8_t {
    None,  // no control of the hands does this now
    A, B, X, Y,
    AHand, XHand, BFist, BMagazine,  // a button, and the gesture that does the same
    LowerRight, UpperRight, LowerLeft, UpperLeft,  // A, B, X and Y by their place, for controllers with other letters
    LeftTrigger, RightTrigger, LeftGrip, RightGrip,
    LeftClick, RightClick, BothClicks,
    LeftUp, LeftDown, LeftLeft, LeftRight, RightDown,  // a stick pushed one way
    Menu,
    EarUp, EarDown, EarLeft, EarRight,  // the right hand beside the head, and its stick
    Scan, Breath, WatchFinger, Wheel, ThumbUp,
    MenuLeftClick, MenuRightClick,  // Menu held with the other stick after a button swap
    RightUp, RightLeft, RightRight,
    IndexLeftA, IndexLeftB, IndexRightA, IndexRightB,  // both controllers carry the same letters
    LeftPad, RightPad, TwoButtons,
    Count
};

// Four bytes a pixel (red, green, blue, alpha; alpha not multiplied in), `size` pixels a side, the first row on top.
std::vector<std::uint8_t> DrawControl(ControlArt art, bool hold, int size);
// The same for any text of art_shapes.h. With `ringed` one for a hold is drawn around it.
std::vector<std::uint8_t> DrawArt(std::string_view text, bool ringed, int size);
// The text a picture is drawn from. Empty for a number that is none.
std::string_view ControlText(ControlArt art);
ControlArt ControlNamed(std::string_view name);  // None for a name that is none
std::string_view ControlName(ControlArt art);
// Translate a logical control only once. Gesture-only illustrations stay on the physical hand.
ControlArt PhysicalArt(ControlArt art, const ControlMap& map);

}  // namespace core
