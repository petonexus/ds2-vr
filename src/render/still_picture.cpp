#include "render/still_picture.h"

#include <cstring>
#include <utility>

namespace render {
namespace {

constexpr UINT kAlign = D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;

UINT Pitch(UINT width) { return (width * 4 + kAlign - 1) / kAlign * kAlign; }

}  // namespace

std::unique_ptr<StillPicture> StillPicture::Create(ID3D12Device* device, UINT width, UINT height, std::string& error) {
    std::unique_ptr<StillPicture> made(new StillPicture);
    made->width_ = width, made->height_ = height;
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
    const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_BUFFER, 0, UINT64{Pitch(width)} * height, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                                   D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    const D3D12_RANGE unread{};
    if (!device || !width || !height ||
        FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&made->buffer_))) ||
        FAILED(made->buffer_->Map(0, &unread, reinterpret_cast<void**>(&made->bytes_)))) {
        error = "no memory for a small picture";
        return nullptr;
    }
    return made;
}

StillPicture::~StillPicture() {
    if (bytes_) buffer_->Unmap(0, nullptr);
}

bool StillPicture::Fill(std::span<const std::uint32_t> pixels) {
    if (pixels.size() != std::size_t{width_} * height_) return false;
    for (UINT y = 0; y < height_; ++y) std::memcpy(bytes_ + std::size_t{y} * Pitch(width_), pixels.data() + std::size_t{y} * width_, std::size_t{width_} * 4);
    return true;
}

bool StillPicture::Record(ID3D12GraphicsCommandList* list, ID3D12Resource* image) const {
    if (!list || !image) return false;
    const auto desc = image->GetDesc();
    if (desc.Width != width_ || desc.Height != height_) return false;
    D3D12_RESOURCE_BARRIER turn{};
    turn.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    turn.Transition = {image, 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_DEST};
    D3D12_TEXTURE_COPY_LOCATION to{image, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, from{buffer_.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
    from.PlacedFootprint.Footprint = {desc.Format, width_, height_, 1, Pitch(width_)};
    list->ResourceBarrier(1, &turn);
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    std::swap(turn.Transition.StateBefore, turn.Transition.StateAfter);
    list->ResourceBarrier(1, &turn);
    return true;
}

}  // namespace render
