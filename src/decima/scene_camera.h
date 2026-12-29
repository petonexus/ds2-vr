// The camera that the game shows, whoever put it there: a scene, a terminal, the player's own view. Read in the executable of DS2
// 1.10.89.0 and never yet checked in the running game.
#pragma once

#include <array>
#include <optional>

namespace decima {

struct TopCamera {
    bool scenes = false;  // put on the view by a scene
    std::optional<std::array<float, 2>> focus;  // metres: from where to where it is sharp. Empty when what is there makes no sense
};

// The last camera of the first enabled view. `cut_every_view` is the place of kCutEveryView (decima/present_gate.h). Nothing without a
// camera, and nothing when its field of view is none.
std::optional<TopCamera> ReadTopCamera(const void* cut_every_view) noexcept;

}  // namespace decima
