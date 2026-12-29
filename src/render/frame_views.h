// Stereo and flat views of the game's copies. Only the headset thread selects and records these.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "render/frame_ring.h"
#include "render/gpu_work.h"
#include "render/sbs_blit.h"

namespace render {

class FrameViews {
public:
    static constexpr std::size_t kMost = 16;
    FrameViews() { known_.reserve(kMost); }
    // Select before recording a frame. The view stays current until the next successful selection.
    // World and backdrop use the same queue. Both must be submitted before selecting another picture.
    const SbsSource* Of(const std::shared_ptr<const RingPicture>& picture, const SbsBlit& blit, const GpuWork& gpu, std::string& error);
    std::size_t size() const { return known_.size(); }

private:
    struct Known {
        std::weak_ptr<const RingPicture> picture;
        ID3D12Resource* texture;  // kept by the source
        DXGI_COLOR_SPACE_TYPE color;
        bool halves;
        std::unique_ptr<SbsSource> source;
        UINT64 last = 0;
    };
    std::vector<Known> known_;
    const SbsSource* current_ = nullptr;
    UINT64 selected_at_ = 0;
};

}  // namespace render
