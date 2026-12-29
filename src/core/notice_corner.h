// The game's own notices in the headset: where it writes them in its interface, and the corner of the view where they are shown.
#pragma once

#include <cstdint>
#include <optional>

#include "core/panel_place.h"
#include "core/subtitles.h"

namespace core {

// Where the game writes its notices in an interface of this size: at the left edge, a little under the middle. His recording of
// 24 December 2026, 34:48 and 35:23, has them 4 to 24 % across and 50 to 62 % down. The band leaves room for longer ones and for a
// second one over the first. Empty for a picture too small to hold any.
PixelRect NoticeRect(std::uint32_t width, std::uint32_t height);

// They stand up at the left of the view, with letters about as large as those of the subtitles, for as long as the game has them up.
// They turn with the head as the subtitles do: late, and not at all for a glance.
class NoticeCorner {
public:
    static constexpr float kLeft = 21, kAbove = 8;  // degrees from straight ahead, to where the middle of a common notice stands
    static constexpr float kTall = 1.5f;            // metres that the interface's whole height would take at the subtitles' distance

    struct Shown {
        PanelPlane plane;
        PixelRect box;  // of the band
        float light = 0;
    };
    // `up`: the game has the panel of a notice up. `picture` is the number of the copy of the band that `box`, what is lit in it, was
    // found in. The copies stop with the panel, so the last one still has the notice before when the next begins: that one is never shown.
    std::optional<Shown> Follow(const EyePair& eyes, std::uint64_t now, bool up, std::uint64_t picture, const PixelRect& box,
                                std::uint32_t band_height);

private:
    SubtitlePlace place_{SubtitlePlace::kDistance, -kAbove};
    Appear light_;
    PixelRect box_;
    std::uint64_t old_ = 0;  // the last copy of a notice that is over
};

}  // namespace core
