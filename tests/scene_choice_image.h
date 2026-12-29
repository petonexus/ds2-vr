// Synthetic interface for the prompt scanner and the GPU copy. Each direction has its own colour.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace fixture {

struct SceneChoiceImage {
    using Pixel = std::uint32_t;
    static constexpr Pixel kWhite = 0xffe0e0e0, kLeft = 0xff4040f8, kRight = 0xff40f840, kUp = 0xff40e0f8, kDown = 0xfff870c0;
    unsigned width, height, x, y, unit;
    std::vector<Pixel> pixels;

    SceneChoiceImage(unsigned w, unsigned h) : width(w), height(h), x(w / 2), y(h * 73 / 100), unit(h / 100), pixels(w * h) {}

    void Fill(unsigned left, unsigned top, unsigned w, unsigned h, Pixel colour) {
        for (unsigned row = top; row < top + h; ++row)
            std::fill_n(pixels.begin() + row * width + left, w, colour);
    }
    void Pad() {
        Fill(x - 2 * unit, y - unit / 2, 4 * unit, unit, kWhite);
        Fill(x - unit / 2, y - 2 * unit, unit, 4 * unit, kWhite);
    }
    void Label(unsigned cx, unsigned cy, Pixel colour) {
        for (unsigned n = 0; n < 7; ++n)
            Fill(cx - 5 * unit + n * unit * 3 / 2, cy - unit, unit, 2 * unit, colour);
    }
    void Four() {
        Pad();
        Label(width / 4, y, kLeft);
        Label(width * 89 / 100, y, kRight);
        Label(x, y - 12 * unit, kUp);
        Label(x, y + 12 * unit, kDown);
    }
};

}  // namespace fixture
