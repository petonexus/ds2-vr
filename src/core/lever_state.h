#pragma once

#include <string>

#include "core/json.h"

namespace core {

// Whether the right hand holds the truck's lever, its steering in percent of the lock (right is positive), and why it was
// last let go.
struct LeverState {
    const char* let_go = "none";
    int steering = 0;
    bool held = false;
    std::string Text() const { return Json().Add("held", held).Add("steering", steering).Add("let_go", let_go).Text(); }
};

// The same of the motorcycle's handlebar: the hands on it (left bit 0, right bit 1), its steering, and why one last let go.
struct BarState {
    const char* let_go = "none";
    int steering = 0;
    unsigned hands = 0;
    std::string Text() const {
        return Json().Add("left", (hands & 1) != 0).Add("right", (hands & 2) != 0).Add("steering", steering).Add("let_go", let_go).Text();
    }
};

}  // namespace core
