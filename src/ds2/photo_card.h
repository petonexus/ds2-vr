// The photo that was just taken, for some seconds at the wrist of the left hand and turned to the eyes.
#pragma once

#include <d3d12.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/pose.h"
#include "render/still_picture.h"
#include "xr/session.h"

namespace render { class GpuWork; }

namespace ds2 {

// Frames that showed the count before a photo, and the photo at the wrist, for the status.
inline std::atomic<std::uint64_t> g_count_frames = 0, g_card_frames = 0;

class PhotoCard {
public:
    static constexpr std::uint64_t kShowsMs = 8000;

    bool Open(ID3D12Device* device, std::string& error);
    // VrPhoto::kSmallWidth by kSmallHeight, in the order of bytes of the headset's images. It takes the place of the one before.
    void Show(std::vector<std::uint32_t> pixels);
    // Once a frame. Without a hand or a photo the overlay is left empty. The time runs from the first frame that has both.
    void Place(xr::Overlay& overlay, render::GpuWork& gpu, const std::optional<core::Pose>& grip, const core::Pose& head, std::uint64_t now);

private:
    std::unique_ptr<render::StillPicture> picture_;
    std::vector<std::uint32_t> next_;
    std::uint64_t until_ = 0, number_ = 0;  // of the picture that `picture_` holds
    std::uint64_t list_ = 0;                // the last one that reads it
};

}  // namespace ds2
