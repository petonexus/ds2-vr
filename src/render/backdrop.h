// A soft continuation of the eyes' picture past its edges, on one plane for both eyes behind the picture.
#pragma once

#include <d3d12.h>
#include <openxr/openxr.h>
#include <wrl/client.h>

#include <array>
#include <memory>
#include <string>

#include "render/sbs_blit.h"

namespace render {

class Backdrop {
public:
    static constexpr UINT kSize = 512;  // near three pixels a degree at the edge of the view, more farther out
    static constexpr float kReachX = 4.7f, kReachY = 3.7f;  // tangents: 78 and 75 degrees from the middle

    static std::unique_ptr<Backdrop> Create(ID3D12Device* device, DXGI_FORMAT target_format, std::string& error);

    // `source` is a bound stereo picture and `drawn` the fields that it was drawn with. It starts and ends in COPY_DEST, the
    // image, kSize on each side, in RENDER_TARGET. False, with nothing recorded, for fields or an image that make no sense.
    // `flat` paints one loud colour instead: whether the headset shows this layer at all is seen at a glance.
    bool Record(ID3D12GraphicsCommandList* list, const SbsSource& source, ID3D12Resource* image,
                const std::array<XrFovf, 2>& drawn, float light, std::string& error, bool flat = false) const;

private:
    Backdrop() = default;
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> target_;
    DXGI_FORMAT target_format_ = DXGI_FORMAT_UNKNOWN;
};

}  // namespace render
