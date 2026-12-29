// A band of a picture of the game, moved to its left edge on the game's own command list, and put back. For a pass that reads
// the left of a picture that was made for another eye.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <span>
#include <string>

namespace render {

// In pixels. Zero rows means the whole picture. The band must fit twice in its width.
struct Band {
    UINT from, width;
    UINT rows = 0;
};

// The two cloud inputs and, when active, one layer of cirrus move in one batch of barriers.
struct BandPicture {
    Microsoft::WRL::ComPtr<ID3D12Resource> picture, scratch;
};
using BandPair = std::array<BandPicture, 2>;
using BandLayers = std::array<BandPicture, 3>;

// A texture as big as the picture and in its format that goes with it, so nobody has to wait for the GPU when the game lets the
// picture go. It holds the original left edge at zero and the band at min(from, width), and rests in COPY_SOURCE.
// Null with the reason in `why`.
ID3D12Resource* BandScratch(ID3D12Resource* picture, const Band& band, std::string& why);

// Record, the picture being in `state` before and after: the left edge and the band go to the scratch, and the band comes back
// over the left edge. Never a copy inside the picture: the two regions overlap.
void MoveBandToEdge(ID3D12GraphicsCommandList* list, std::span<const BandPicture> images, D3D12_RESOURCE_STATES state, const Band& band);
// Record, the picture being in `state` before and after: the left edge comes back from the scratch.
void PutEdgeBack(ID3D12GraphicsCommandList* list, std::span<const BandPicture> images, D3D12_RESOURCE_STATES state, const Band& band);

}  // namespace render
