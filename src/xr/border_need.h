// How much of the border round a picture the eyes can look at. Only that much is drawn: a head that is still sees none of it.
#pragma once

#include <openxr/openxr.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "xr/convert.h"

namespace xr {

struct BorderPart {
    std::uint32_t left = 0, top = 0, right = 0, bottom = 0;  // pixels past the picture
    bool any() const { return left || top || right || bottom; }
    bool operator==(const BorderPart&) const = default;
};

// Pixels more than a head needs that goes on as it does: it can also get quicker, and an image may stay on for longer than its refresh.
// `speed` in radians a second. A pixel at the outer edge is a fortieth of a degree.
inline float BorderSpare(float speed) {
    const float degrees = speed * 57.29578f;
    return degrees < 1 ? 0 : std::min(8 + .8f * degrees, 48.f);
}

// Adds what an eye sees past `shown`, whose picture is `width` by `height` pixels, when it looks as `sees` does, and `spare` pixels more.
// No more than `most`.
inline void Widen(BorderPart& part, const XrView& shown, const XrView& sees, std::uint32_t width, std::uint32_t height, const BorderPart& most, float spare = 0) {
    const auto turn = core::Multiply(core::Conjugate(ToCore(shown.pose).orientation), ToCore(sees.pose).orientation);
    const float left = std::tan(shown.fov.angleLeft), right = std::tan(shown.fov.angleRight), up = std::tan(shown.fov.angleUp), down = std::tan(shown.fov.angleDown);
    const float across = static_cast<float>(width) / (right - left), upward = static_cast<float>(height) / (up - down);
    const auto need = [spare](std::uint32_t& side, float pixels, std::uint32_t limit) {
        // A tenth of a pixel is the same field in other numbers.
        if (pixels + spare > .1f) side = std::max(side, static_cast<std::uint32_t>(std::min(std::ceil(pixels + spare), static_cast<float>(limit))));
    };
    // A straight edge stays straight from another look, so the corners reach farthest.
    for (const float x : {sees.fov.angleLeft, sees.fov.angleRight}) for (const float y : {sees.fov.angleDown, sees.fov.angleUp}) {
        const auto ray = core::Rotate(turn, {std::tan(x), std::tan(y), -1});
        if (!(ray.z < -.05f)) {
            part = most;
            return;
        }
        const float at = ray.x / -ray.z, over = ray.y / -ray.z;
        need(part.left, (left - at) * across, most.left), need(part.right, (at - right) * across, most.right);
        need(part.top, (over - up) * upward, most.top), need(part.bottom, (down - over) * upward, most.bottom);
    }
}

// For both eyes: as they look now, and as they will look in `soon` if the head goes on turning, which it does at `speed`.
inline std::array<BorderPart, 2> NeededBorder(const std::array<XrView, 2>& shown, const std::array<XrView, 2>& views, const std::array<XrPosef, 2>& soon,
                                              float speed, std::uint32_t width, std::uint32_t height, std::uint32_t border_x, std::uint32_t border_y) {
    std::array<BorderPart, 2> out{};
    if (!width || !height || (!border_x && !border_y)) return out;
    for (std::size_t eye = 0; eye < 2; ++eye) {
        auto later = views[eye];
        later.pose = soon[eye];
        for (const auto& sees : {views[eye], later})
            Widen(out[eye], shown[eye], sees, width, height, {border_x, border_y, border_x, border_y}, BorderSpare(speed));
    }
    return out;
}

// The border of the image that is on. The game is late now and then, and the last image then stays on for longer than the head's guess
// reaches. It is drawn once more before the eyes come to the end of its border, and then with all of it.
class ShownBorder {
public:
    // For an image that is drawn now, with room for `most`.
    std::array<BorderPart, 2> Draw(const std::array<BorderPart, 2>& need, const BorderPart& most) {
        drawn_ = runs_out_ ? std::array{most, most} : need;
        runs_out_ = false;
        return drawn_;
    }
    // For the same image once more.
    void Stay(const std::array<BorderPart, 2>& need) {
        for (std::size_t eye = 0; eye < 2; ++eye) {
            const auto &a = need[eye], &b = drawn_[eye];
            runs_out_ |= a.left > b.left || a.top > b.top || a.right > b.right || a.bottom > b.bottom;
        }
    }
    bool runs_out() const { return runs_out_; }

private:
    std::array<BorderPart, 2> drawn_{};
    bool runs_out_ = false;
};

}  // namespace xr
