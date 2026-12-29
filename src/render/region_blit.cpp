#include "render/region_blit.h"

#include "RegionVS.h"
#include "RegionPS.h"

#include <algorithm>

namespace render {
namespace {

using Microsoft::WRL::ComPtr;

bool Supports(ID3D12Device* device, DXGI_FORMAT format, D3D12_FORMAT_SUPPORT1 capability) {
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support{};
    support.Format = format;
    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof support)) &&
           (support.Support1 & capability) == capability;
}

// The format an image of this one can have been made with, so it can be viewed as the target. Unknown for any other.
DXGI_FORMAT Backing(DXGI_FORMAT target) {
    switch (target) {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_TYPELESS;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_TYPELESS;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

bool Encoded(DXGI_FORMAT target) { return target == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || target == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB; }

// How the picture is read so that an encoded target gives its colours back: decoded when the target encodes, as they are
// when it does not. Unknown when a view of a typed picture cannot be had.
DXGI_FORMAT ViewFormat(DXGI_FORMAT picture, bool encoded) {
    switch (picture) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return encoded ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return encoded ? DXGI_FORMAT_B8G8R8A8_UNORM_SRGB : DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return encoded ? picture : DXGI_FORMAT_UNKNOWN;
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM: return encoded ? DXGI_FORMAT_UNKNOWN : picture;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

bool SameDevice(ID3D12Device* device, ID3D12Resource* resource) {
    ComPtr<IUnknown> wanted, actual;
    return SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&wanted))) &&
           SUCCEEDED(resource->GetDevice(IID_PPV_ARGS(&actual))) && wanted.Get() == actual.Get();
}

void Transition(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {texture, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list->ResourceBarrier(1, &barrier);
}

}  // namespace

std::unique_ptr<RegionBlit> RegionBlit::Create(ID3D12Device* device, DXGI_FORMAT target_format, std::string& error) {
    if (!device || Backing(target_format) == DXGI_FORMAT_UNKNOWN || !Supports(device, target_format, D3D12_FORMAT_SUPPORT1_RENDER_TARGET)) {
        error = "unsupported format of the subtitles' image";
        return nullptr;
    }
    std::unique_ptr<RegionBlit> blit(new RegionBlit);
    blit->device_ = device;
    blit->target_format_ = target_format;
    const D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    D3D12_ROOT_PARAMETER params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[0].DescriptorTable = {1, &range};
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants = {0, 0, 3};
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    const D3D12_ROOT_SIGNATURE_DESC root{2, params, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> binary;
    if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &binary, nullptr)) ||
        FAILED(device->CreateRootSignature(0, binary->GetBufferPointer(), binary->GetBufferSize(), IID_PPV_ARGS(&blit->root_)))) {
        error = "the device did not create the subtitles' root signature";
        return nullptr;
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
    pipeline.pRootSignature = blit->root_.Get();
    pipeline.VS = {RegionVS, sizeof RegionVS};
    pipeline.PS = {RegionPS, sizeof RegionPS};
    pipeline.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pipeline.SampleMask = UINT_MAX;
    pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pipeline.RasterizerState.DepthClipEnable = TRUE;
    pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pipeline.NumRenderTargets = 1;
    pipeline.RTVFormats[0] = target_format;
    pipeline.SampleDesc.Count = 1;
    const D3D12_DESCRIPTOR_HEAP_DESC target{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    if (FAILED(device->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&blit->pipeline_))) ||
        FAILED(device->CreateDescriptorHeap(&target, IID_PPV_ARGS(&blit->target_)))) {
        error = "the device did not create the subtitles' pipeline or render target";
        return nullptr;
    }
    return blit;
}

std::unique_ptr<RegionView> RegionBlit::Bind(ID3D12Resource* picture, std::string& error) const {
    const auto format = picture ? ViewFormat(picture->GetDesc().Format, Encoded(target_format_)) : DXGI_FORMAT_UNKNOWN;
    if (format == DXGI_FORMAT_UNKNOWN || !SameDevice(device_.Get(), picture) ||
        !Supports(device_.Get(), format, D3D12_FORMAT_SUPPORT1_SHADER_LOAD)) {
        error = "the subtitles' picture cannot be read in this format on this device";
        return nullptr;
    }
    std::unique_ptr<RegionView> bound(new RegionView);
    bound->texture_ = picture;
    const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (FAILED(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&bound->views_)))) {
        error = "the device did not create the subtitles' view";
        return nullptr;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = format;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = 1;
    device_->CreateShaderResourceView(picture, &view, bound->views_->GetCPUDescriptorHandleForHeapStart());
    return bound;
}

bool RegionBlit::Record(ID3D12GraphicsCommandList* list, const RegionView& view, ID3D12Resource* image, float light,
                        const core::PixelRect& box, std::string& error) const {
    if (!list || !image || !SameDevice(device_.Get(), image)) {
        error = "the subtitles' picture and image must be on the blit's device";
        return false;
    }
    const auto size = view.texture_->GetDesc(), target = image->GetDesc();
    // An empty box is the whole picture; any other must lie inside it.
    const bool part = box.width && box.height;
    const std::uint64_t wide = part ? box.width : size.Width, tall = part ? box.height : size.Height;
    const bool fits = (target.Width == wide && target.Height == tall) ||
                      (target.Width == size.Width && target.Height == size.Height);
    if (target.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || !fits ||
        target.DepthOrArraySize != 1 || target.MipLevels != 1 || target.SampleDesc.Count != 1 || target.SampleDesc.Quality ||
        (target.Format != target_format_ && target.Format != Backing(target_format_)) ||
        !(target.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) ||
        (part && (std::uint64_t{box.left} + box.width > size.Width || std::uint64_t{box.top} + box.height > size.Height))) {
        error = "the headset did not supply an image the size of what is to be drawn";
        return false;
    }

    auto* picture = view.texture_.Get();
    Transition(list, picture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    ID3D12DescriptorHeap* shaders[]{view.views_.Get()};
    list->SetDescriptorHeaps(1, shaders);
    list->SetGraphicsRootSignature(root_.Get());
    list->SetGraphicsRootDescriptorTable(0, view.views_->GetGPUDescriptorHandleForHeapStart());
    list->SetPipelineState(pipeline_.Get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(wide), static_cast<float>(tall), 0, 1};
    const D3D12_RECT whole{0, 0, static_cast<LONG>(wide), static_cast<LONG>(tall)};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &whole);
    D3D12_RENDER_TARGET_VIEW_DESC rtv{};
    rtv.Format = target_format_;
    rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    const auto handle = target_->GetCPUDescriptorHandleForHeapStart();
    device_->CreateRenderTargetView(image, &rtv, handle);
    list->OMSetRenderTargets(1, &handle, FALSE, nullptr);
    const struct {
        float light;
        int left, top;
    } drawn{std::clamp(light, 0.0f, 1.0f), part ? static_cast<int>(box.left) : 0, part ? static_cast<int>(box.top) : 0};
    list->SetGraphicsRoot32BitConstants(1, 3, &drawn, 0);
    list->DrawInstanced(3, 1, 0, 0);
    Transition(list, picture, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    return true;
}

}  // namespace render
