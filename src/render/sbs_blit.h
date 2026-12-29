// Sample an SDR, side-by-side D3D12 capture into the two OpenXR colour slices.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <memory>
#include <optional>
#include <string>

#include "core/magazines.h"
#include "render/sbs_copy.h"

namespace xr {
struct BorderPart;
struct DrawnEyes;
}

namespace render {

struct MagazineView {
    const core::Magazines& items;
    const xr::DrawnEyes& eyes;
    float separation;
    bool bare = false;  // a dense middle comes over the picture later, and what it shows lies behind them
};

// Accept explicitly identified Rec.709 SDR or HDR10 PQ / BT.2020. Refuse every unknown space.
std::optional<SbsTransfer> SbsTransferForColorSpace(DXGI_COLOR_SPACE_TYPE space);
std::optional<SbsLayout> DescribeSbs(const D3D12_RESOURCE_DESC& source, SbsTransfer transfer);

class SbsSource {
private:
    friend class SbsBlit;
    friend class Backdrop;  // reads the same bound picture
    SbsSource() = default;
    SbsLayout layout_{};
    UINT views_count_ = 0;
    Microsoft::WRL::ComPtr<ID3D12Resource> texture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> views_;
};

class SbsBlit {
public:
    static std::unique_ptr<SbsBlit> Create(ID3D12Device* device, DXGI_FORMAT target_format, UINT eye_width, UINT eye_height,
                                           std::string& error);

    // The completed capture and immutable source view must stay alive until the reading list retires.
    std::unique_ptr<SbsSource> Bind(ID3D12Resource* source, SbsTransfer transfer, std::string& error) const;
    // Keep the full mono image and fill only slice zero for an OpenXR quad.
    std::unique_ptr<SbsSource> BindPlane(ID3D12Resource* source, SbsTransfer transfer, std::string& error) const;

    // The capture starts and ends in COPY_DEST. The acquired OpenXR image starts and ends in RENDER_TARGET.
    // Record once for the pair and submit on the OpenXR queue. Sharpness applies only to a pixel-matched stereo pair. `drawn` tells
    // where straight ahead is in it: the middle of the view gets half as much again.
    // `scope`: both eyes get the right one's picture, and black past its edge.
    bool Record(ID3D12GraphicsCommandList* list, const SbsSource& source, ID3D12Resource* eyes,
                std::string& error, float light = 1, float sharpness_percent = 65,
                const MagazineView* magazines = nullptr, SbsCopy* recorded = nullptr,
                const xr::DrawnEyes* drawn = nullptr, const std::array<xr::BorderPart, 2>* around = nullptr, bool scope = false) const;

    // An image larger than the eyes has the picture in its middle, pixel for pixel. Past the edge the picture folds back, softer
    // the farther out: a head that is quicker than the picture sees that and no black. `around` says how much of it to draw, null:
    // all. The rest is black. "set own.border 0" keeps all of it black and 2 paints it magenta, to tell what one sees there.
    static inline const std::atomic<double>* border = nullptr;

private:
    SbsBlit() = default;
    std::unique_ptr<SbsSource> BindViews(ID3D12Resource* source, SbsTransfer transfer, UINT views, std::string& error) const;
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipeline_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> srgb_detail_, magazine_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> targets_;
    DXGI_FORMAT target_format_ = DXGI_FORMAT_UNKNOWN;
    UINT eye_width_ = 0, eye_height_ = 0;
};

}  // namespace render
