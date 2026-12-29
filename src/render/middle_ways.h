// How the middle that DLSS makes a second time is laid on the headset's image.
#pragma once

#include <atomic>

namespace render {

struct MiddleWays {
    using Switch = const std::atomic<double>*;
    // `middle.on`: it stands pixel for pixel on that image, so that nothing is read between two of its pixels, where the finest third of the
    // detail is lost (decima::MiddleOf, DenseEyes::Finish). For a trial: 1 has it whatever the form.
    static inline Switch on_pixels = nullptr;
    // `middle.eyes`: 0 both eyes, 1 only the left one, 2 only the right one. For a trial that compares the two at the same moment.
    static inline Switch eyes = nullptr;

    // `middle.strength`: how strongly it is laid there, 0: as DenseEyes does it, less on whole pixels. For a trial.
    static inline Switch strength = nullptr;

    // `middle.plants`: how much of what the middle, or a larger eye, saw more is left out of grass, 0 to 1 (middle_plants.hlsl). At 1, as every
    // opening starts, grass looks as it does in the eye's own picture: with more of it, blades look cut out of paper (R40 headset test).
    static inline Switch plants = nullptr;
    // `middle.trees`: how much of that trees and bushes lose too, told from grass by how high they stand over the ground (middle_tall.hlsl). 0: nothing.
    static inline Switch trees = nullptr;
    // `picture.lean`: the mod's own passes for the larger eyes and for the headset's image read less for the same picture (`shrinkthree` and
    // `gainthree` in eye_stops.hlsl, `finish` in dense_eyes.hlsl). 0 reads as before, for a trial. With the larger eyes, all of them drawn, a pair took
    // 1.14 ms less in the simulator at rest and 1.01 in slow looks (26 December 2026, run S002, eight visits each, error .05 and .16). Their own clocks
    // tell of .36 ms of that; the card also stood still for .3 to .4 ms less. Where the rest comes from is not known.
    static inline Switch lean = nullptr;
    static constexpr double kLean = 1;  // what every opening starts with
    static bool Lean() { return lean && lean->load(std::memory_order_relaxed) > 0; }

    static float Of(Switch way, unsigned eye) {
        const auto only = eyes ? static_cast<int>(eyes->load(std::memory_order_relaxed)) : 0;
        return way && (only <= 0 || only == static_cast<int>(eye) + 1) ? static_cast<float>(way->load(std::memory_order_relaxed)) : 0;
    }
    // While the mod runs, in every picture that the player can choose, also in the two that have such middles only while the card has no room for
    // their larger eyes (ds2/picture_form.h).
    static inline std::atomic<bool> chosen = false;
    static bool OnPixels(unsigned eye) { return chosen.load(std::memory_order_relaxed) || Of(on_pixels, eye) > 0; }
};

}  // namespace render
