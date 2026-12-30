// Which picture of ours stands for a button that the game asks for. It names what works at that moment: in the world the controllers
// have other meanings than in a menu (core::WorldButtons), and some of the game's buttons are a gesture there.
#pragma once

#include <optional>

#include "core/control_art.h"
#include "core/fit.h"

namespace ds2 {

struct AskedButton {
    int button;  // EDeviceFunction
    bool hold;
    int function;  // EDSFunction: what the player would do with it
};

struct PictureStyle {
    bool hands = true;      // the gesture beside the button, where there is one
    bool by_place = false;  // a button by its place on the controller, not by its letter
    core::MenuButton menu_button = core::MenuButton::LeftMenu;
};

// Nothing for a button that this does not know: the game's own picture stays.
std::optional<core::ControlArt> PictureOf(const AskedButton& asked, bool world, PictureStyle style);

}  // namespace ds2
