#include "render/frame_views.h"

#include <algorithm>
#include <utility>

namespace render {

const SbsSource* FrameViews::Of(const std::shared_ptr<const RingPicture>& picture, const SbsBlit& blit, const GpuWork& gpu,
                                std::string& error) {
    const auto submitted = gpu.submitted();
    if (current_ && submitted > selected_at_) {
        for (auto& known : known_) if (known.source.get() == current_) known.last = submitted;
        selected_at_ = submitted;
    }
    // Keep the current binding even when the next one fails. That frame may still use the old picture.
    // Retire at most one old texture per selection. Do not empty a full cache or wait on the headset thread.
    const auto unused = [&](const Known& known) { return known.source.get() != current_ && known.picture.expired() && gpu.finished(known.last); };
    if (const auto old = std::ranges::find_if(known_, unused); old != known_.end()) known_.erase(old);
    const auto select = [&](Known& known) {
        selected_at_ = submitted;
        current_ = known.source.get();
        return current_;
    };
    for (auto& known : known_) {
        if (known.texture == picture->texture.Get() && known.color == picture->color && known.halves == picture->halves) {
            return select(known);
        }
    }
    const auto transfer = SbsTransferForColorSpace(picture->color);
    if (!transfer) {
        error = "the game's picture has no color space that is known";
        return nullptr;
    }
    if (known_.size() >= kMost) {
        // A texture can carry both mono and stereo views. If the ring still owns them all, drop just the oldest idle view.
        auto oldest = known_.end();
        for (auto i = known_.begin(); i != known_.end(); ++i) {
            if (i->source.get() != current_ && (oldest == known_.end() || i->last < oldest->last)) oldest = i;
        }
        if (oldest == known_.end() || !gpu.finished(oldest->last)) {
            error = "the graphics card did not release the old views";
            return nullptr;
        }
        known_.erase(oldest);
    }
    auto made = picture->halves ? blit.Bind(picture->texture.Get(), *transfer, error) : blit.BindPlane(picture->texture.Get(), *transfer, error);
    if (!made) return nullptr;
    known_.push_back({picture, picture->texture.Get(), picture->color, picture->halves, std::move(made)});
    return select(known_.back());
}

}  // namespace render
