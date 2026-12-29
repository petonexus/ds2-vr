#include "picture.h"

namespace judge {

Gray ToGray(const Picture& picture) {
    Gray gray{picture.width, picture.height, std::vector<std::uint8_t>(static_cast<std::size_t>(picture.width) * picture.height)};
    const std::uint8_t* in = picture.rgb.data();
    for (std::uint8_t& out : gray.px) {
        out = static_cast<std::uint8_t>((77 * in[0] + 150 * in[1] + 29 * in[2] + 128) >> 8);  // weights sum to 256
        in += 3;
    }
    return gray;
}

double Mean(const Gray& gray) {
    std::uint64_t total = 0;
    for (const std::uint8_t value : gray.px) total += value;
    return gray.px.empty() ? 0.0 : static_cast<double>(total) / static_cast<double>(gray.px.size());
}

Gray Halve(const Gray& gray, int times) {
    Gray now = gray;
    for (int step = 0; step < times; ++step) {
        Gray next{now.width / 2, now.height / 2, {}};
        next.px.resize(static_cast<std::size_t>(next.width) * next.height);
        for (int y = 0; y < next.height; ++y) {
            const std::uint8_t* top = now.row(2 * y);
            const std::uint8_t* bottom = now.row(2 * y + 1);
            std::uint8_t* out = next.px.data() + static_cast<std::size_t>(y) * next.width;
            for (int x = 0; x < next.width; ++x) {
                out[x] = static_cast<std::uint8_t>((top[2 * x] + top[2 * x + 1] + bottom[2 * x] + bottom[2 * x + 1] + 2) >> 2);
            }
        }
        now = std::move(next);
    }
    return now;
}

int HalvingsFor(int width) {
    int times = 0;
    while ((width >> times) > 320) ++times;
    return times;
}

}  // namespace judge
