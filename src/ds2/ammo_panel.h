// Rounds by the gun on the right, or case condition above the left watch while holding the spray.
#pragma once

#include <d3d12.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "core/ammo_count.h"
#include "core/case_left.h"
#include "core/pose.h"
#include "core/spray_hand.h"
#include "render/panel_picture.h"
#include "render/panel_ui.h"
#include "xr/session.h"

namespace render { class GpuWork; }

namespace ds2 {

// Of the gun that follows the tracked right hand now. The counts are the game's own; nothing is written.
std::optional<core::AmmoCount> AmmoInHand(std::uint64_t now);

class AmmoPanel {
public:
    bool Open(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT format, std::string& error);
    // The tracked left grip with the spray out, the right one otherwise. The direction only selects the case.
    void Place(xr::Overlay& overlay, render::GpuWork& gpu, const std::optional<core::Pose>& grip,
               const core::Pose& head, const core::SprayState& spray, std::uint64_t now);
    // What draws them, for the sign that shows while no gun can be up (ds2/dark_sign.h). Null if it could not be made.
    render::PanelUi* ui() const { return ui_.get(); }
    render::PanelPicture* picture() const { return picture_.get(); }

private:
    std::unique_ptr<render::PanelUi> ui_;
    std::unique_ptr<render::PanelPicture> picture_;  // after the layout, so it goes first: it draws in the layout's context
    std::optional<core::AmmoCount> count_;
    core::CaseWatch case_;
    std::uint64_t at_ = 0;
};

std::string AmmoPanelJson(std::uint64_t now);
std::string WristCaseJson(std::uint64_t now);

}  // namespace ds2
