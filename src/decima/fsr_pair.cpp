#include "decima/fsr_pair.h"

#include <cmath>

namespace decima::fsr {
namespace {

// First path: equal tiles, two actual eyes, no crop, no frame interpolation in the game.
// The same limits apply to the guide writer. Never cross the seam by rounding half a tile.
bool Supported(const Frame& frame) noexcept {
    const auto [w, h] = frame.drawn;
    const auto [out, high] = frame.shown;
    if (!frame.draw || !frame.generation || w < 128 || w > 8192 || h < 16 || h > 4096 ||
        out < w || out > 8192 || high < h || high > 4096 || EyeSplit(w) * 2 != w || EyeSplit(out) * 2 != out) return false;
    if (!frame.inverted_depth || !frame.jittered_vectors || !frame.render_resolution_vectors ||
        frame.motion_pixels != sky::VectorScale{-.5f * static_cast<float>(w), .5f * static_cast<float>(h)}) return false;
    for (auto v : frame.jitter_pixels) if (!(std::abs(v) <= 1)) return false;
    for (std::size_t i = 0; i < 2; ++i) {
        if (frame.camera.eyes[i].viewport != std::array<int, 4>{0, 0, i ? w : w / 2, h}) return false;
        const auto sight = sky::SightOf(frame.camera, i, frame.drawn);
        if (!sight || !(sight->near_plane > .0001f) || !std::isfinite(sight->near_plane)) return false;
        for (auto x : sight->position) if (!std::isfinite(x)) return false;
    }
    return true;
}

}  // namespace

std::optional<Dispatch> Pair::Begin(const Frame& frame) noexcept {
    if (pending_ || !Supported(frame) || (before_ && frame.generation == before_->generation && frame.draw <= before_->draw)) {
        Forget();
        return {};
    }
    // A motion vector is relative to the record, not to the copied tile. The right record spans both tiles.
    // FSR takes pixels. Halve the horizontal *left* scale once, keep the original right and both vertical scales.
    auto left = frame.motion_pixels;
    left[0] *= .5f;
    Dispatch job{
        {dlss::TileOf(frame.drawn, frame.shown, dlss::Eye::Left), left, frame.jitter_pixels},
        {dlss::TileOf(frame.drawn, frame.shown, dlss::Eye::Right), frame.motion_pixels, frame.jitter_pixels},
        true, {}
    };
    if (!frame.reset && before_ && frame.generation == before_->generation &&
        frame.drawn == before_->drawn && frame.shown == before_->shown) {
        const auto fraction = [](const Eye& eye) -> sky::VectorScale {
            return {eye.motion_pixels[0] / static_cast<float>(eye.tile.drawn.width),
                    eye.motion_pixels[1] / static_cast<float>(eye.tile.drawn.height)};
        };
        const sky::Motion motion{fraction(job.left), fraction(job.right), frame.inverted_depth,
                                 frame.jittered_vectors, frame.render_resolution_vectors};
        job.guides = sky::Between(before_->camera, frame.camera, frame.drawn, motion, sky::kQuickLook);
        job.reset = !job.guides;
    }
    pending_ = frame;
    return job;
}

bool Pair::Complete(std::uint64_t draw, bool left, bool right) noexcept {
    if (!left || !right || !pending_ || pending_->draw != draw) {
        Forget();
        return false;
    }
    before_ = pending_;
    pending_.reset();
    return true;
}

}  // namespace decima::fsr
