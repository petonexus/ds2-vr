// What the headset's lists read the interface's pictures through, one view for each texture of the rings. It never waits.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "render/gpu_work.h"
#include "render/region_blit.h"
#include "render/region_ring.h"

namespace render {

class RegionViews {
public:
    static constexpr std::size_t kMost = 20;  // the four textures of the subtitles, the wrist, the notices and the prompts, and four that go

    RegionViews() { known_.reserve(kMost); }
    // Drops what the rings no longer have, once the GPU has read it. Null while there is no room, and when the picture cannot be
    // read, with the reason in `error`.
    const RegionView* Of(const std::shared_ptr<const RegionPicture>& picture, const RegionBlit& blit, const GpuWork& gpu, std::string& error);
    void Drawn(const RegionView* view, UINT64 list);  // the number of the list that reads it
    std::uint64_t bytes() const;  // of the textures that it keeps, four bytes a pixel

private:
    struct Known {
        std::weak_ptr<const RegionPicture> picture;
        Microsoft::WRL::ComPtr<ID3D12Resource> texture;
        std::unique_ptr<RegionView> view;
        UINT64 list = 0;
    };
    std::vector<Known> known_;
};

}  // namespace render
