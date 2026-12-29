// The flat screen that takes over from the world for menus and cutscenes: where it stands, and how one fades into the other.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

#include "core/eyes.h"
#include "core/frame_heads.h"
#include "core/panel_place.h"
#include "core/projection.h"

namespace core {

// Metres. About 80 degrees wide: the small print of the menus is readable, and the middle of them needs no turn of the head.
inline constexpr float kScreenAway = 2.5f, kScreenWidth = 4.2f, kScreenHeight = 2.3f;
// How wide it is for a picture of that shape, width by height.
inline float ScreenWidth(float shape) { return std::min(kScreenWidth, kScreenHeight * shape); }

// Upright, at the height of the eyes and facing them, this far along the heading of the head. It stays there afterwards.
Pose ScreenBefore(const EyePair& eyes, float distance);

// A temporary screen for all the labels of a choice. Place it once, in view of both eyes, leaving the scene's anchor alone.
PanelPlane ChoiceScreen(const EyePair& eyes, const std::array<Frustum, 2>& fields, float aspect);

// The head as it stands from the place where it was as the screen was put there: upright, with the screen straight ahead.
Pose HeadBefore(const Pose& screen, float distance, const Pose& head);

// When the flat screen is to be put before the eyes: as it opens, and again when the player centres his view. The headset's own button
// moves the space under everything that stands. The screen kept its old numbers there, and was 18 degrees to his left after he
// centred on a loading screen (S015, 38:15 of the voice). `space` counts both, that button and the panel's.
class StandingScreen {
public:
    bool Moves(bool opened, bool tracked, std::uint64_t space) {
        if (opened || space != space_) placed_ = false;
        space_ = space;
        if (placed_ || !tracked) return false;
        return placed_ = true;
    }

private:
    bool placed_ = false;
    std::uint64_t space_ = 0;
};

// Both pictures must come from the same board exit, from cameras close in position, direction and roll.
bool NearbyBoardViews(const PictureHead::BoardView& screen, const PictureHead::BoardView& pair);

// The first screen and first named stereo submission observed for a board exit.
struct BoardPresentation {
    std::uint64_t exit = 0, screen = 0, stereo = 0;
    float light = 0;
    bool Submit(const PictureHead& head, bool flat, float exposure, std::uint64_t now, std::uint64_t tracked_lease);
};

// One kind of picture darkens, then the other lightens. A confirmed board return can cross at half light.
class Fade {
public:
    static constexpr std::uint64_t kHalfMs = 120;  // to dark, and again as long to light

    struct Shown {
        bool flat;
        float light;  // from 0 to 1
        bool changed;  // this frame is the first of its kind
    };
    // Once per frame, with the kind of picture there is now. The shown kind follows it after the dark.
    Shown Follow(bool flat, std::uint64_t now, bool confirmed_return = false);

private:
    std::optional<bool> flat_;
    std::uint64_t light_ = 0;  // in milliseconds of half a fade
    std::uint64_t last_ = 0;
};

}  // namespace core
