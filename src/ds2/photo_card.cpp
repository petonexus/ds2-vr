#include "ds2/photo_card.h"

#include <utility>

#include "core/wrist.h"
#include "ds2/vr_photo.h"
#include "render/gpu_work.h"

namespace ds2 {
namespace {

constexpr float kWidth = .13f;              // metres: twice the monitor's, for a picture says less at its size
constexpr float kNear = .15f, kFar = 1.1f;  // from the eyes; past an arm it is not the player's hand

}  // namespace

bool PhotoCard::Open(ID3D12Device* device, std::string& error) {
    picture_ = render::StillPicture::Create(device, VrPhoto::kSmallWidth, VrPhoto::kSmallHeight, error);
    return picture_ != nullptr;
}

void PhotoCard::Show(std::vector<std::uint32_t> pixels) { next_ = std::move(pixels); }

void PhotoCard::Place(xr::Overlay& overlay, render::GpuWork& gpu, const std::optional<core::Pose>& grip, const core::Pose& head, std::uint64_t now) {
    overlay.draw = nullptr;
    overlay.shown = {};
    if (!picture_ || !grip) return;
    if (!next_.empty() && gpu.finished(list_)) {
        until_ = picture_->Fill(next_) ? now + kShowsMs : 0;
        next_.clear();
        ++number_;
    }
    if (now >= until_) return;
    const auto place = core::WristCounter(*grip, false, head);
    const float away = core::Length(head.position - place.position);
    if (away < kNear || away > kFar) return;
    const auto& turn = place.orientation;
    overlay.width = VrPhoto::kSmallWidth, overlay.height = VrPhoto::kSmallHeight;
    overlay.plane = {{{turn.x, turn.y, turn.z, turn.w}, {place.position.x, place.position.y, place.position.z}}, kWidth, kWidth * overlay.height / overlay.width};
    overlay.pixels = {number_, {0, 0, overlay.width, overlay.height}, 1};
    overlay.draw = [this, &gpu](ID3D12Resource* image) {
        std::string error;
        bool recorded = false;
        const bool ran = gpu.TryOverlay([&](ID3D12GraphicsCommandList* list) { recorded = picture_->Record(list, image); }, error);
        if (ran) list_ = gpu.submitted();
        return ran && recorded;
    };
    overlay.shown = [] { ++g_card_frames; };
}

}  // namespace ds2
