#include "render/picture_band.h"

#include <wrl/client.h>

#include <array>

using Microsoft::WRL::ComPtr;

namespace render {
namespace {

// The name under which the game's picture keeps ours.
struct __declspec(uuid("9b7f1d52-3c0a-4e68-a7d4-6e21b5c8f093")) BandName;
constexpr const GUID& kBand = __uuidof(BandName);

D3D12_RESOURCE_BARRIER Change(ID3D12Resource* picture, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {picture, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    return barrier;
}

void Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* to, UINT to_left, ID3D12Resource* from, UINT from_left, UINT width, UINT height) {
    D3D12_TEXTURE_COPY_LOCATION target{}, source{};
    target.pResource = to;
    source.pResource = from;
    const D3D12_BOX box{from_left, 0, 0, from_left + width, height, 1};
    list->CopyTextureRegion(&target, to_left, 0, 0, &source, &box);
}

constexpr auto kSource = D3D12_RESOURCE_STATE_COPY_SOURCE, kDest = D3D12_RESOURCE_STATE_COPY_DEST;

void Transition(ID3D12GraphicsCommandList* list, std::span<const BandPicture> images, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after,
                D3D12_RESOURCE_STATES scratch_before = kSource, D3D12_RESOURCE_STATES scratch_after = kSource) {
    std::array<D3D12_RESOURCE_BARRIER, 2 * std::tuple_size_v<BandLayers>> barriers;
    UINT count = 0;
    for (const auto& image : images) {
        barriers[count++] = Change(image.picture.Get(), before, after);
        if (scratch_before != scratch_after) barriers[count++] = Change(image.scratch.Get(), scratch_before, scratch_after);
    }
    list->ResourceBarrier(count, barriers.data());
}

}  // namespace

ID3D12Resource* BandScratch(ID3D12Resource* picture, const Band& band, std::string& why) {
    const auto desc = picture->GetDesc();
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.SampleDesc.Count != 1 || desc.MipLevels != 1 ||
        desc.DepthOrArraySize != 1 || !band.width || 2 * static_cast<UINT64>(band.width) > desc.Width ||
        band.from + static_cast<UINT64>(band.width) > desc.Width || band.rows > desc.Height) {
        why = "the picture has no room for the band";
        return nullptr;
    }
    ComPtr<IUnknown> kept;
    UINT size = sizeof(IUnknown*);
    if (SUCCEEDED(picture->GetPrivateData(kBand, &size, kept.GetAddressOf())) && kept) {
        ComPtr<ID3D12Resource> known;
        if (SUCCEEDED(kept.As(&known))) {
            const auto has = known->GetDesc();
            if (has.Width == desc.Width && has.Height == desc.Height && has.Format == desc.Format) return known.Get();
        }
        why = "the picture already keeps a scratch of another size";
        return nullptr;
    }
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12Resource> made;
    auto plain = desc;
    plain.Alignment = 0;
    plain.Flags = D3D12_RESOURCE_FLAG_NONE;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    if (FAILED(picture->GetDevice(IID_PPV_ARGS(&device))) ||
        FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &plain, D3D12_RESOURCE_STATE_COPY_SOURCE, nullptr,
                                               IID_PPV_ARGS(&made))) ||
        FAILED(picture->SetPrivateDataInterface(kBand, made.Get()))) {
        why = "no scratch for the band";
        return nullptr;
    }
    made->SetName(L"ds2vr cloud band");
    return made.Get();
}

void MoveBandToEdge(ID3D12GraphicsCommandList* list, std::span<const BandPicture> images, D3D12_RESOURCE_STATES state, const Band& band) {
    if (images.size() != 2 && images.size() != 3) return;
    const UINT height = band.rows ? band.rows : images[0].picture->GetDesc().Height;
    Transition(list, images, state, kSource, kSource, kDest);
    // The left edge and the band's source usually overlap. Keep their union in one copy, including for touching bands.
    const bool together = band.from <= band.width;
    for (const auto& image : images) {
        Copy(list, image.scratch.Get(), 0, image.picture.Get(), 0, together ? band.from + band.width : band.width, height);
        if (!together) Copy(list, image.scratch.Get(), band.width, image.picture.Get(), band.from, band.width, height);
    }
    Transition(list, images, kSource, kDest, kDest, kSource);
    for (const auto& image : images)
        Copy(list, image.picture.Get(), 0, image.scratch.Get(), together ? band.from : band.width, band.width, height);
    Transition(list, images, kDest, state);
}

void PutEdgeBack(ID3D12GraphicsCommandList* list, std::span<const BandPicture> images, D3D12_RESOURCE_STATES state, const Band& band) {
    if (images.size() != 2 && images.size() != 3) return;
    const UINT height = band.rows ? band.rows : images[0].picture->GetDesc().Height;
    Transition(list, images, state, kDest);
    for (const auto& image : images) Copy(list, image.picture.Get(), 0, image.scratch.Get(), 0, band.width, height);
    Transition(list, images, kDest, state);
}

}  // namespace render
