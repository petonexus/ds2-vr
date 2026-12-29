#include "render/snapshot.h"

#include <wincodec.h>

namespace render {
namespace {

using Microsoft::WRL::ComPtr;

// The same bytes as WIC names them. Null when the format is not an 8-bit one.
const GUID* WicFormat(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return &GUID_WICPixelFormat32bppRGBA;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        return &GUID_WICPixelFormat32bppBGRA;
    default:
        return nullptr;
    }
}

void Change(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, UINT subresource, D3D12_RESOURCE_STATES from,
            D3D12_RESOURCE_STATES to) {
    if (from == to) return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {texture, subresource, from, to};
    list->ResourceBarrier(1, &barrier);
}

}  // namespace

std::unique_ptr<Snapshot> Snapshot::Record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
                                           ID3D12Resource* texture, UINT slice, D3D12_RESOURCE_STATES state,
                                           std::string& error) {
    const D3D12_RESOURCE_DESC description = texture->GetDesc();
    auto snapshot = Prepare(device, description, {0, 0, static_cast<UINT>(description.Width), description.Height}, error);
    if (snapshot) snapshot->Copy(list, texture, slice, state);
    return snapshot;
}

std::unique_ptr<Snapshot> Snapshot::Prepare(ID3D12Device* device, const D3D12_RESOURCE_DESC& description, Part part, std::string& error) {
    if (WicFormat(description.Format) == nullptr || description.SampleDesc.Count != 1) {
        error = "cannot take a picture of texture format " + std::to_string(description.Format);
        return nullptr;
    }
    if (!part.width || !part.height || part.x + UINT64{part.width} > description.Width || part.y + UINT64{part.height} > description.Height) {
        error = "the picture has no such part";
        return nullptr;
    }
    std::unique_ptr<Snapshot> snapshot(new Snapshot);
    snapshot->part_ = part;
    auto cut = description;
    cut.Width = part.width, cut.Height = part.height;
    cut.DepthOrArraySize = cut.MipLevels = 1;
    cut.Alignment = 0;
    device->GetCopyableFootprints(&cut, 0, 1, 0, &snapshot->layout_, nullptr, nullptr, &snapshot->bytes_);

    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC buffer{};
    buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width = snapshot->bytes_;
    buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
    buffer.SampleDesc.Count = 1;
    buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
                                               nullptr, IID_PPV_ARGS(&snapshot->buffer_)))) {
        error = "no memory for the picture";
        return nullptr;
    }
    return snapshot;
}

void Snapshot::Copy(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, UINT slice, D3D12_RESOURCE_STATES state) const {
    const UINT subresource = slice * texture->GetDesc().MipLevels;
    D3D12_TEXTURE_COPY_LOCATION from{texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
    from.SubresourceIndex = subresource;
    D3D12_TEXTURE_COPY_LOCATION to{buffer_.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
    to.PlacedFootprint = layout_;
    const D3D12_BOX box{part_.x, part_.y, 0, part_.x + part_.width, part_.y + part_.height, 1};
    Change(list, texture, subresource, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyTextureRegion(&to, 0, 0, 0, &from, &box);
    Change(list, texture, subresource, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
}

bool Snapshot::Save(const std::filesystem::path& file, std::string& error, bool preserve_alpha, UINT width, UINT height) const {
    void* pixels = nullptr;
    if (FAILED(buffer_->Map(0, nullptr, &pixels))) {
        error = "the picture cannot be read back";
        return false;
    }
    const D3D12_SUBRESOURCE_FOOTPRINT& size = layout_.Footprint;
    if (!width || !height) width = size.Width, height = size.Height;
    const bool scaled = width != size.Width || height != size.Height;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICBitmapSource> encoded;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = preserve_alpha ? GUID_WICPixelFormat32bppBGRA : GUID_WICPixelFormat24bppBGR;
    const bool saved =
        SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateBitmapFromMemory(size.Width, size.Height, *WicFormat(size.Format), size.RowPitch,
                                                  static_cast<UINT>(bytes_), static_cast<BYTE*>(pixels), &bitmap)) &&
        (!scaled || (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
                     SUCCEEDED(scaler->Initialize(bitmap.Get(), width, height, WICBitmapInterpolationModeHighQualityCubic)))) &&
        SUCCEEDED(WICConvertBitmapSource(format, scaled ? static_cast<IWICBitmapSource*>(scaler.Get()) : bitmap.Get(), &encoded)) &&
        SUCCEEDED(factory->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(width, height)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
        SUCCEEDED(frame->WriteSource(encoded.Get(), nullptr)) && SUCCEEDED(frame->Commit()) &&
        SUCCEEDED(encoder->Commit());
    const D3D12_RANGE nothing_written{0, 0};
    buffer_->Unmap(0, &nothing_written);
    if (!saved) error = "cannot write " + file.string();
    return saved;
}

std::vector<std::uint32_t> Snapshot::Small(UINT width, UINT height) const {
    void* bytes = nullptr;
    if (!width || !height || FAILED(buffer_->Map(0, nullptr, &bytes))) return {};
    const D3D12_SUBRESOURCE_FOOTPRINT& size = layout_.Footprint;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICBitmapSource> as_before;  // the scaler may answer in another order of bytes than it was given
    std::vector<std::uint32_t> pixels(std::size_t{width} * height);
    const bool read =
        SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateBitmapFromMemory(size.Width, size.Height, *WicFormat(size.Format), size.RowPitch,
                                                  static_cast<UINT>(bytes_), static_cast<BYTE*>(bytes), &bitmap)) &&
        SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
        SUCCEEDED(scaler->Initialize(bitmap.Get(), width, height, WICBitmapInterpolationModeFant)) &&
        SUCCEEDED(WICConvertBitmapSource(*WicFormat(size.Format), scaler.Get(), &as_before)) &&
        SUCCEEDED(as_before->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.size() * 4), reinterpret_cast<BYTE*>(pixels.data())));
    const D3D12_RANGE nothing_written{0, 0};
    buffer_->Unmap(0, &nothing_written);
    if (!read) return {};
    for (auto& pixel : pixels) pixel |= 0xFF000000;
    return pixels;
}

}  // namespace render
