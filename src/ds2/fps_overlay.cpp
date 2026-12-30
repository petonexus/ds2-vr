#include "ds2/fps_overlay.h"

#include "ds2/vr_photo.h"
#include "render/gpu_work.h"

namespace ds2 {
namespace {

// Keep the swapchain intact across a photo. The crop distinguishes the counter from a photo with the same revision.
constexpr auto kWidth = VrPhoto::kSmallWidth, kHeight = VrPhoto::kSmallHeight;
static_assert(render::kFpsWidth < kWidth && render::kFpsHeight < kHeight);

}  // namespace

bool FpsOverlay::Open(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT format, std::string& error) {
    tried_ = true;
    ui_ = std::make_unique<render::PanelUi>();
    picture_ = render::PanelPicture::Create(device, queue, format, ui_->context(), error);
    if (!picture_) return false;
    // Prepare the digits in both sizes, both captions and the dashes before the first measurement.
    ui_->FrameCounter({1234, 5678, 90, true, false, 125}, 123, kWidth, kHeight);
    ui_->FrameCounter({90, 0, 90, true, false, 10000}, 456, kWidth, kHeight);
    ui_->FrameCounter({.external = true}, 78, kWidth, kHeight);
    ui_->SetLanguage(core::UiLanguage::Portuguese);
    ui_->FrameCounter({30, 80, 90, true, false, 125}, 90, kWidth, kHeight);
    ui_->FrameCounter({}, 90, kWidth, kHeight);
    if (picture_->Warm(ui_->draw_data(), error)) return true;
    picture_.reset();
    return false;
}

void FpsOverlay::Hide() {
    meter_ = {};
    active_ = false;
}

bool FpsOverlay::Place(xr::Overlay& overlay, render::GpuWork& gpu, const core::EyePair& eyes, const std::array<core::Frustum, 2>& fields,
                       core::UiLanguage language, unsigned hz) {
    if (!picture_ || overlay.draw) return false;
    active_ = true;
    ui_->SetLanguage(language);
    ui_->FrameCounter(reading(), hz, kWidth, kHeight);
    const auto at = core::FpsCorner(eyes, fields, static_cast<float>(render::kFpsWidth) / render::kFpsHeight);
    const auto& q = at.pose.orientation;
    const auto& p = at.pose.position;
    overlay.image_width = kWidth;
    overlay.image_height = kHeight;
    overlay.width = render::kFpsWidth;
    overlay.height = render::kFpsHeight;
    overlay.plane = {{{q.x, q.y, q.z, q.w}, {p.x, p.y, p.z}}, at.width, at.height};
    overlay.pixels = {ui_->picture(), {0, 0, overlay.width, overlay.height}, 1};
    overlay.draw = [this, &gpu](ID3D12Resource* image) {
        std::string error;
        bool recorded = false;
        const bool ran = gpu.TryOverlay([&](ID3D12GraphicsCommandList* list) {
            recorded = picture_->Record(list, ui_->draw_data(), image, error);
        }, error);
        return ran && recorded;
    };
    return true;
}

}  // namespace ds2
