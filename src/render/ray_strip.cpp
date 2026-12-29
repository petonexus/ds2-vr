#include "render/ray_strip.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace render {

std::unique_ptr<RayStrip> RayStrip::Create(ID3D12Device* device, DXGI_FORMAT format, std::string& error) {
    std::unique_ptr<RayStrip> strip(new RayStrip);
    const D3D12_DESCRIPTOR_HEAP_DESC one{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    if (!device || FAILED(device->CreateDescriptorHeap(&one, IID_PPV_ARGS(&strip->target_)))) {
        error = "no place for the view of the wheel's ray";
        return nullptr;
    }
    strip->device_ = device;
    strip->format_ = format;
    return strip;
}

bool RayStrip::Record(ID3D12GraphicsCommandList* list, ID3D12Resource* image) const {
    if (!list || !image) return false;
    const auto desc = image->GetDesc();
    if (desc.Width != kWide || desc.Height != kLong || !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) return false;
    D3D12_RENDER_TARGET_VIEW_DESC view{};
    view.Format = format_;
    view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    const auto target = target_->GetCPUDescriptorHandleForHeapStart();
    device_->CreateRenderTargetView(image, &view, target);

    // The panel's cyan. An sRGB image takes light and encodes it, any other one holds the code itself.
    const bool encodes = format_ == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || format_ == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    const auto clear = [&](float alpha, const D3D12_RECT* parts, UINT count) {
        constexpr float kCyan[]{90 / 255.f, 210 / 255.f, 240 / 255.f};
        float colour[4]{0, 0, 0, alpha};
        for (std::size_t i = 0; i < std::size(kCyan); ++i) colour[i] = (encodes ? std::pow(kCyan[i], 2.2f) : kCyan[i]) * alpha;
        list->ClearRenderTargetView(target, colour, count, parts);
    };
    clear(0, nullptr, 0);
    constexpr float kLight = .6f, kSide = .35f, kFades = .3f;  // the line, its sides, and the part of its way in which it comes up at the hand
    constexpr LONG kBand = 4, kEnd = kLong;
    for (LONG top = 0; top < kEnd; top += kBand) {
        const float gone = (static_cast<float>(kEnd - top) - kBand / 2.f) / kEnd, light = kLight * std::min(gone / kFades, 1.f);
        const D3D12_RECT middle{2, top, kWide - 2, top + kBand}, sides[]{{1, top, 2, top + kBand}, {kWide - 2, top, kWide - 1, top + kBand}};
        clear(light, &middle, 1);
        clear(light * kSide, sides, 2);
    }
    return true;
}

}  // namespace render
