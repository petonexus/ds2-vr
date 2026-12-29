// Draw one picture of a RegionRing, or one part of it, into an image of the headset, darkened by a light. For a small quad,
// like the subtitles or the box of a prompt.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <memory>
#include <string>

#include "core/subtitles.h"

namespace render {

// A ring picture, ready to be read by the shader. Hold the picture of the ring as well as this, until the list that reads
// them retires: the ring copies over a picture that nobody holds.
class RegionView {
private:
    friend class RegionBlit;
    RegionView() = default;
    Microsoft::WRL::ComPtr<ID3D12Resource> texture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> views_;
};

class RegionBlit {
public:
    // `target_format` is the format of the images to draw into: 8 bits in four channels, RGBA or BGRA, sRGB or not.
    // Null, with the reason in `error`, when the device refuses it.
    static std::unique_ptr<RegionBlit> Create(ID3D12Device* device, DXGI_FORMAT target_format, std::string& error);

    // Null, with the reason in `error`, for a picture that is not 8 bits in four channels, or whose own encoding could
    // not be undone by the target's.
    std::unique_ptr<RegionView> Bind(ID3D12Resource* picture, std::string& error) const;

    // The picture starts and ends in COPY_DEST. The image, as big as `box` or the whole picture (draw at top left),
    // starts and ends in RENDER_TARGET. Every channel is multiplied by `light`, from 0 to 1, so a premultiplied alpha stays
    // premultiplied. The colours of an sRGB target are the colours of the picture: it is read through an sRGB view, and the
    // alpha is copied as it is.
    bool Record(ID3D12GraphicsCommandList* list, const RegionView& view, ID3D12Resource* image, float light,
                const core::PixelRect& box, std::string& error) const;

private:
    RegionBlit() = default;
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> target_;
    DXGI_FORMAT target_format_ = DXGI_FORMAT_UNKNOWN;
};

}  // namespace render
