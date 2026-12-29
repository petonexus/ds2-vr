// The picture of the ray from the right hand to the wheel of items: a thin line of calm light, soft at its sides and at the hand.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <memory>
#include <string>

namespace render {

class RayStrip {
public:
    static constexpr UINT kWide = 8, kLong = 64;

    // `format` is the overlay swapchain's, the session plan's colour format.
    static std::unique_ptr<RayStrip> Create(ID3D12Device* device, DXGI_FORMAT format, std::string& error);

    // `image` is kWide by kLong and in RENDER_TARGET, before and after. Its top is the end at the wheel, and its alpha premultiplied.
    // It is always the same picture, so an image needs it once. False, with nothing recorded, for any other image.
    bool Record(ID3D12GraphicsCommandList* list, ID3D12Resource* image) const;

private:
    RayStrip() = default;
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> target_;
    DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
};

}  // namespace render
