// Pictures as the judge sees them: decoded colour in, brightness for every measurement.
#pragma once

#include <cstdint>
#include <vector>

namespace judge {

// What a decoder hands over: 8-bit RGB rows, width * height * 3 bytes.
struct Picture {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgb;

    bool Valid() const {
        return width > 0 && height > 0 && rgb.size() == static_cast<std::size_t>(width) * height * 3;
    }
    bool SameSize(const Picture& other) const { return width == other.width && height == other.height; }
    // Pixel for pixel, with no tolerance: a frozen picture is exactly the one before.
    bool Identical(const Picture& other) const { return SameSize(other) && rgb == other.rgb; }
};

// One byte of brightness for every pixel.
struct Gray {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> px;

    const std::uint8_t* row(int y) const { return px.data() + static_cast<std::size_t>(y) * width; }
};

Gray ToGray(const Picture& picture);
double Mean(const Gray& gray);

// Averages every 2 x 2 pixels, `times` times.
Gray Halve(const Gray& gray, int times = 1);

// How many halvings bring a picture this wide to at most 320 pixels, where a measurement is cheap.
int HalvingsFor(int width);

}  // namespace judge
