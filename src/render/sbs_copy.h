// A recorded eye copy, without a dependency on the graphics device.
#pragma once

#include <dxgiformat.h>

namespace render {

enum class SbsTransfer { Linear, Srgb, Pq2020 };
enum class SbsDecode : unsigned { Hardware, Srgb, Pq2020 };

struct SbsLayout {
    DXGI_FORMAT view_format;
    unsigned eye_width;
    unsigned height;
    SbsDecode decode;
};

// The immutable view and the constants of one recorded eye copy. An empty record has no source.
struct SbsCopy {
    SbsLayout source{};
    unsigned width = 0, height = 0, views = 0;
    float detail_percent = 0;
    unsigned fresh_eyes = 0, empty_eyes = 0;  // bit i when the draw list contains this model for eye i
    bool PixelMatched() const {
        return views == 2 && width && height && width == source.eye_width && height == source.height;
    }
};

}  // namespace render
