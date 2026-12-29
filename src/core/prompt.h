// The game's interaction prompts in the headset: the band of its interface that holds them, the box of one in that band, and
// where a prompt stands in the view.
#pragma once

#include <algorithm>
#include <cstdint>

#include "core/subtitles.h"

namespace core {

// Where the game writes an interaction prompt (its button and the name of the action) in an interface of this size: low and
// a little right of the middle. The band takes in a little more below the text, for letters that hang under the line, and
// ends where the subtitles' begins, so that neither part takes the other's pixels. Empty for a picture too small to hold one.
PixelRect PromptRect(std::uint32_t width, std::uint32_t height);
inline constexpr float kPromptBand = .16f;  // the share of the interface's height that the band takes
// Where the prompts stand in the view: at the subtitles' reading distance, with their lower edge just over the subtitles' band
// so that the two stay clear of each other, and as large as it takes for their letters to be read at a glance.
struct PromptView {
    // The letters take this share of the interface's height: 41 pixels of the 2304 of run S025 (004). The box says
    // nothing about them, because one box holds all the actions that the game offers at the same time.
    static constexpr float kLetters = 41.0f / 2304.0f;
    static constexpr float kTall = .045f;  // metres that they stand at the standard distance: 1.5 of the subtitles' lines of speech
    static constexpr float kWidest = 1.5f, kTallest = .28f;  // metres of the whole box there: 46 and 9 degrees
    static constexpr float kGap = .3f;                       // degrees between the box and the subtitles' band

    // The box of the prompts at the standard distance, in metres. Zero when there is no box to draw.
    struct Size {
        float width = 0, height = 0;
    };
    static Size Of(const PixelRect& box, float interface_height);
    // Degrees between the middle of the subtitles' band and the middle of a box this tall that stands clear of it.
    static float Clear(float height);
    // How far below the eyes that box stands when the subtitles stand `subtitle_below` degrees below them.
    static float Below(float subtitle_below, float height) { return std::max(0.f, subtitle_below - Clear(height)); }

    // `height` is of the box at the standard distance. A short interaction can be over before the previous heading catches up.
    std::optional<Pose> Follow(const EyePair& eyes, std::uint64_t now, bool offered, float distance, float below, float height,
                               bool speech = false);

private:
    SubtitlePlace place_;
    std::optional<std::uint64_t> away_;
    bool under_ = false;
};

}  // namespace core
