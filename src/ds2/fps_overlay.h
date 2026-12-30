// The optional head-relative counter uses the wrist photo's slot when there is no photo to show.
#pragma once

#include <memory>
#include <string>

#include "core/fps_meter.h"
#include "render/panel_picture.h"
#include "render/panel_ui.h"
#include "xr/session.h"

namespace render { class GpuWork; }

namespace ds2 {

class FpsOverlay {
public:
    bool tried() const { return tried_; }
    bool Open(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT format, std::string& error);
    bool active() const { return active_; }
    void Hide();
    // Returns false while the slot belongs to a photo or if the counter could not open.
    bool Place(xr::Overlay& overlay, render::GpuWork& gpu, const core::EyePair& eyes, const std::array<core::Frustum, 2>& fields,
               core::UiLanguage language, unsigned hz);
    void Observe(std::uint64_t now, std::uint64_t pairs, bool submitted, bool generated, bool external,
                 std::optional<std::int64_t> pair_gap_ns = {}) {
        using enum core::FpsFrame;
        meter_.Observe(now, pairs, !submitted ? Missed : generated ? Generated : Submitted, external, pair_gap_ns);
    }
    core::FpsReading reading() const { return meter_.reading(); }

private:
    core::FpsMeter meter_;
    std::unique_ptr<render::PanelUi> ui_;
    std::unique_ptr<render::PanelPicture> picture_;
    bool tried_ = false, active_ = false;
};

}  // namespace ds2
