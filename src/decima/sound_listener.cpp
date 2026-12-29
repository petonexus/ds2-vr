#include "decima/sound_listener.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

namespace decima {
namespace {

template <typename T>
bool Read(const T* source, T& value) noexcept {
    __try {
        value = *source;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace

std::optional<WorldPlace> ReadPlace(const WorldPlace* place) noexcept {
    WorldPlace copy;
    if (!place || !Read(place, copy)) return {};
    return copy;
}

std::optional<WorldPlace> ReadPlace(const SoundPlace* place) noexcept {
    SoundPlace copy;
    if (!place || !Read(place, copy)) return {};
    const auto& [front, top, position] = copy;
    return WorldPlace{{position[0], position[2], position[1]}, {}, {front[0], front[2], front[1]}, {top[0], top[2], top[1]}, 0};
}

std::optional<WorldPlace> ListenAt(const WorldPlace& place, const ViewFrustum& camera, const ViewFrustum& eyes) noexcept {
    // The cameras are of the frame before, so a fast vehicle may have left them behind a little.
    constexpr double kSame = 1.5;
    WorldPlace out = place;
    double apart = 0;
    for (std::size_t i = 0; i < 3; ++i) {
        const double off = place.position[i] - camera.position[i];
        apart += off * off;
        out.position[i] += eyes.position[i] - camera.position[i];
    }
    if (!(apart < kSame * kSame)) return {};
    out.right = eyes.axis_right;
    out.forward = eyes.axis_forward;
    out.up = eyes.axis_up;
    return out;
}

}  // namespace decima
