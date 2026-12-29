#include "render/region_views.h"

#include <utility>

namespace render {

const RegionView* RegionViews::Of(const std::shared_ptr<const RegionPicture>& picture, const RegionBlit& blit, const GpuWork& gpu,
                                  std::string& error) {
    std::erase_if(known_, [&](const Known& known) { return known.picture.expired() && gpu.finished(known.list); });
    for (const auto& known : known_) {
        if (known.texture == picture->texture) return known.view.get();
    }
    if (known_.size() >= kMost) return nullptr;
    auto made = blit.Bind(picture->texture.Get(), error);
    if (!made) return nullptr;
    known_.push_back({picture, picture->texture, std::move(made)});
    return known_.back().view.get();
}

void RegionViews::Drawn(const RegionView* view, UINT64 list) {
    for (auto& known : known_) if (known.view.get() == view) known.list = list;
}

std::uint64_t RegionViews::bytes() const {
    std::uint64_t all = 0;
    for (const auto& known : known_) {
        const auto size = known.texture->GetDesc();
        all += size.Width * size.Height * 4;
    }
    return all;
}

}  // namespace render
