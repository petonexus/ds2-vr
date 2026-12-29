#include "decima/view_match.h"

#include <cmath>
#include <limits>

namespace decima {
namespace {

bool Perspective(const ViewFrustum& f) {
    return f.projection_mode == 0 && f.near_plane > 0 && f.far_plane > f.near_plane && std::isfinite(f.far_plane) &&
           f.left < f.right && f.bottom < f.top && std::isfinite(f.left) && std::isfinite(f.right) &&
           std::isfinite(f.bottom) && std::isfinite(f.top);
}

bool Finite(const auto& values) {
    for (const auto value : values) if (!std::isfinite(value)) return false;
    return true;
}

}  // namespace

bool SameProjectedView(const ProducedCamera& produced, const SourceView& source) noexcept {
    const auto& a = produced.camera;
    const auto& b = source.camera;
    if (produced.viewport != source.viewport || a.frustum != b.frustum ||
        a.plane_count != b.plane_count || a.planes != b.planes) return false;
    const auto& rect = source.viewport;
    const double width = static_cast<double>(rect[2]) - rect[0];
    const double height = static_cast<double>(rect[3]) - rect[1];
    if (width <= 0 || height <= 0) return false;

    const float dx = b.camera_to_projected[4] - a.camera_to_projected[4];
    const float dy = b.camera_to_projected[6] - a.camera_to_projected[6];
    if (!(std::abs(dx) * width <= 1 && std::abs(dy) * height <= 1)) return false;
    // Native clip space is X, depth, Z, W. A subpixel jitter adds dx*W to X and dy*W to Z.
    for (int i = 0; i < 16; ++i) {
        if (i != 4 && i != 6 && a.camera_to_projected[i] != b.camera_to_projected[i]) return false;
        const int row = i % 4;
        const float shift = row == 0 ? dx : row == 2 ? dy : 0;
        const float actual = b.world_to_projected[i];
        const float base = a.world_to_projected[i];
        if (!std::isfinite(actual) || !std::isfinite(base)) return false;
        if (!shift) {
            if (actual != base) return false;
            continue;
        }
        const float offset = shift * a.world_to_projected[i - row + 3];
        const float rounding = 4 * std::numeric_limits<float>::epsilon() * (std::abs(base) + std::abs(offset));
        if (std::abs(actual - (base + offset)) > rounding) return false;
    }
    return true;
}

bool ValidPerspective(const ViewFrustum& f) noexcept {
    return Perspective(f) && Finite(f.position) && Finite(f.axis_right) && Finite(f.axis_forward) && Finite(f.axis_up);
}

bool ValidCamera(const CameraState& camera) noexcept {
    if (camera.plane_count != 6 || !ValidPerspective(camera.frustum) || !Finite(camera.planes) ||
        !Finite(camera.camera_to_projected) || !Finite(camera.world_to_projected)) return false;
    for (std::size_t i = 0; i < camera.planes.size(); i += 4) {
        if (camera.planes[i] == 0 && camera.planes[i + 1] == 0 && camera.planes[i + 2] == 0) return false;
    }
    return true;
}

}  // namespace decima
