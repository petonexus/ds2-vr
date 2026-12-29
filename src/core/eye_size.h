// The size of the game's picture, from the size of the headset's eyes. Each eye is half of the picture, so two eyes of the size
// the headset recommends are a picture of twice the width. The picture is as wide as it is tall times 16 over 9, in blocks of
// 256 by 144, so that the game's own fit of its picture to a shape leaves it whole, and the width and height are blocks of 16.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace core {

struct PictureSize {
    std::uint32_t width = 0, height = 0;
    friend bool operator==(PictureSize, PictureSize) = default;
};

// 1280 x 720 up to 4096 x 2304. A Quest 3 at its highest asks 5120 x 2880, which fills a card of 16 GB: outside the pairs the
// game then draws 9 pictures a second in the simulator and 3 with the headset streaming, too few for the eyes to come up.
inline constexpr unsigned kLeastBlocks = 5, kMostBlocks = 16;
// 3584 x 2016 while a frame-generation layer is loaded. At 4096 x 2304 the game and OFXR take 13.0 GB; with the headset's streaming
// beside them a card of 16 GB is full, and the pairs fall from 32 a second to 16. Here they take 11.9 GB and draw 38.
inline constexpr unsigned kMostBlocksWithFrameGeneration = 14;

// The picture of k blocks, k the whole number that puts two eyes nearest the recommended size in pixels. Zero for no size.
inline PictureSize PictureForEyes(std::uint32_t eye_width, std::uint32_t eye_height, unsigned most = kMostBlocks) {
    if (!eye_width || !eye_height) return {};
    const double blocks = std::sqrt(2.0 * eye_width * eye_height / (256.0 * 144.0));
    const auto k = static_cast<std::uint32_t>(std::clamp<long>(std::lround(blocks), kLeastBlocks, most));
    return {256 * k, 144 * k};
}

// Whether a picture is no longer the one a session was opened for. A picture with no size says nothing.
inline bool PictureChanged(PictureSize opened_for, PictureSize now) { return now.width && now.height && now != opened_for; }

}  // namespace core
