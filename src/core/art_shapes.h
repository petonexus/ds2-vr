// The shapes of a picture that is written down as a short text, for control_art.cpp to draw in pixels and for the panel to draw as
// lines and areas. So the same hand looks the same in the game's prompts and in the panel.
//
// A picture is a list of parts, drawn one over the other in a square of 96 units, x to the right and y down:
//   w|d|y SHAPE n...     a shape in white, dark or amber
//   use NAME k x y       another text, k times as large, its middle moved by x and y; `flip` instead mirrors it first
//   over NAME k x y      the same, with a dark gap between it and what is under it
//   say C k x y t        a letter 40 units high, times k, its middle at x and y, in dark lines t thick before that
// The shapes: disc x y r; ring x y r t; arc x y r t from to (degrees, clockwise from the right); line t x:y x:y ...;
// poly r x:y x:y ... (r rounds it, outwards); box x0 y0 x1 y1 r.
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace core {

inline constexpr float kArtUnits = 96;

struct ArtPoint {
    float x = 0, y = 0;
    bool operator==(const ArtPoint&) const = default;
};

struct ArtShape {
    enum class Kind : std::uint8_t { Disc, Ring, Arc, Line, Poly, Box };
    enum class Ink : std::uint8_t { White, Dark, Amber };
    Kind kind = Kind::Disc;
    Ink ink = Ink::Dark;
    float size = 0;          // the radius, or how round the corners of Poly and Box are; Poly grows by it
    float thick = 0;         // of the line of Ring, Arc and Line
    float from = 0, to = 0;  // of Arc
    float wider = 0;         // the shape reaches this much farther out: the gap around another
    std::vector<ArtPoint> at;  // the middle, the points of Line, the corners of Poly, the upper left and the lower right one of Box
};

// `scale` is about the middle of the square. A name or a shape that is not known is left out.
std::vector<ArtShape> ReadArt(std::string_view text, float scale = 1);

}  // namespace core
