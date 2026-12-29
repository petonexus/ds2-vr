// The game's subtitles in the headset: where they are in the picture of its interface, whether any are there, and where a
// small panel shows them before the player.
#pragma once

#include <cstdint>
#include <optional>

#include "core/eyes.h"

namespace core {

struct PixelRect {
    std::uint32_t left = 0, top = 0, width = 0, height = 0;
    bool operator==(const PixelRect&) const = default;
};
// Where the game writes its subtitles in an interface of this size: a band across the middle, near the bottom. Its width
// follows the height, so a wide screen does not widen it. Empty for a picture too small to hold any.
PixelRect SubtitleRect(std::uint32_t width, std::uint32_t height);
inline constexpr float kSubtitleBand = .18f;  // the share of the interface's height that the band takes

// A light that follows whether there is something to show, by the half fade of the screen.
class Appear {
public:
    float Follow(bool shown, std::uint64_t now);  // from 0 to 1

private:
    std::uint64_t light_ = 0, last_ = 0;
};

// Where a panel stands before the player: this far from the head, some degrees below the level of the eyes, upright and
// facing them. The subtitles use it, and so does the screen of the wrist. It turns with the head late, and not at all for
// a glance of a few degrees, so a look aside finds it where it was. Looking up or down does not move it.
class SubtitlePlace {
public:
    static constexpr float kDistance = 1.75f, kBelow = 15, kSlack = 10;  // metres, degrees, degrees: the subtitles' own place
    static constexpr float kWidth = 1.2f;  // metres that the subtitles' band is shown at there: about the angle it takes on a screen
    static constexpr float kSeconds = 0.5f;  // time to come two thirds of the way back before the head

    explicit SubtitlePlace(float distance = kDistance, float below = kBelow) : distance_(distance), below_(below) {}

    Pose Follow(const EyePair& eyes, std::uint64_t now);
    // A new distance and angle for the next Follow. It does not start over: the place keeps the heading it had.
    void Set(float distance, float below) {
        distance_ = distance;
        below_ = below;
    }
    void Restart();  // the next place is straight ahead of the head, as at the first

private:
    float distance_, below_;
    std::optional<float> heading_;  // radians to the left of -Z
    bool turning_ = false;
    std::uint64_t last_ = 0;
};

}  // namespace core
