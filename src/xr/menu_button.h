// Apply once to a fresh OpenXR sample, before the panel, scene controls and gamepad read it.
#pragma once

#include <utility>

#include "core/fit.h"
#include "xr/touch_input.h"

namespace xr {

inline void BindMenu(ControllerFrame& frame, core::MenuButton binding) {
    if (binding == core::MenuButton::LeftMenu || !frame.focused) return;
    auto& left = frame.input.left;
    auto& stick = binding == core::MenuButton::LeftStick ? left : frame.input.right;
    // Missing input is not a button release. Keep each binding's availability with its value,
    // even when the runtime exposes the stick click but reserves Menu for itself.
    std::swap(left.menu, stick.stick_click);
    std::swap(left.menu_inactive, stick.click_inactive);
}

}  // namespace xr
