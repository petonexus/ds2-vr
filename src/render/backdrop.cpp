#include "render/backdrop.h"

#include "BackdropPS.h"
#include "StereoVS.h"

#include <algorithm>
#include <cmath>

namespace render {
namespace {

using Microsoft::WRL::ComPtr;

// The constants of sbs_blit.hlsl, then those of backdrop.hlsl.
struct Copy {
    UINT eye_width, source_height, width, height, start, image_width, decode;
    float light, detail_gain;
};
struct Beyond {
    float eyes[2][4];
    float reach[2];
};

template <class T> constexpr UINT kWords = sizeof(T) / sizeof(UINT);

void Transition(ID3D12GraphicsCommandList* list, ID3D12Resource* texture, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {texture, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list->ResourceBarrier(1, &barrier);
}

}  // namespace

std::unique_ptr<Backdrop> Backdrop::Create(ID3D12Device* device, DXGI_FORMAT target_format, std::string& error) {
    if (!device) {
        error = "no device for the backdrop";
        return nullptr;
    }
    std::unique_ptr<Backdrop> made(new Backdrop);
    made->device_ = device;
    made->target_format_ = target_format;
    const D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    D3D12_ROOT_PARAMETER params[3]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[0].DescriptorTable = {1, &range};
    params[1].ParameterType = params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants = {0, 0, kWords<Copy>};
    params[2].Constants = {1, 0, kWords<Beyond>};
    for (auto& param : params) param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    const D3D12_ROOT_SIGNATURE_DESC root{3, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> binary;
    if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &binary, nullptr)) ||
        FAILED(device->CreateRootSignature(0, binary->GetBufferPointer(), binary->GetBufferSize(), IID_PPV_ARGS(&made->root_)))) {
        error = "the device did not create the backdrop's root signature";
        return nullptr;
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
    pipeline.pRootSignature = made->root_.Get();
    pipeline.VS = {StereoVS, sizeof StereoVS};
    pipeline.PS = {BackdropPS, sizeof BackdropPS};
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
    if (FAILED(device->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&made->pipeline_))) ||
        FAILED(device->CreateDescriptorHeap(&target, IID_PPV_ARGS(&made->target_)))) {
        error = "the device did not create the backdrop's pipeline";
        return nullptr;
    }
    return made;
}

bool Backdrop::Record(ID3D12GraphicsCommandList* list, const SbsSource& source, ID3D12Resource* image,
                      const std::array<XrFovf, 2>& drawn, float light, std::string& error, bool flat) const {
    const auto target_size = image ? image->GetDesc() : D3D12_RESOURCE_DESC{};
    if (!list || source.views_count_ != 2 || target_size.Width != kSize || target_size.Height != kSize ||
        !(target_size.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) {
        error = "the backdrop needs a stereo picture and an image of its own size";
        return false;
    }
    Beyond beyond{{}, {kReachX, kReachY}};
    for (std::size_t eye = 0; eye < 2; ++eye) {
        const auto& f = drawn[eye];
        const float edges[4]{std::tan(f.angleLeft), std::tan(f.angleRight), std::tan(f.angleDown), std::tan(f.angleUp)};
        if (!(edges[0] > -3 && edges[0] < -.1f && edges[1] > .1f && edges[1] < 3 &&
              edges[2] > -3 && edges[2] < -.1f && edges[3] > .1f && edges[3] < 3)) {
            error = "no backdrop for this field of view";
            return false;
        }
        std::copy_n(edges, 4, beyond.eyes[eye]);
    }
    const auto& layout = source.layout_;
    const Copy copy{layout.eye_width, layout.height, kSize, kSize, 0, 2 * layout.eye_width, static_cast<UINT>(layout.decode), light, 0};

    auto* input = source.texture_.Get();
    Transition(list, input, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    ID3D12DescriptorHeap* shaders[]{source.views_.Get()};
    list->SetDescriptorHeaps(1, shaders);
    list->SetGraphicsRootSignature(root_.Get());
    list->SetGraphicsRootDescriptorTable(0, source.views_->GetGPUDescriptorHandleForHeapStart());
    list->SetGraphicsRoot32BitConstants(1, kWords<Copy>, &copy, 0);
    list->SetGraphicsRoot32BitConstants(2, kWords<Beyond>, &beyond, 0);
    list->SetPipelineState(pipeline_.Get());
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(kSize), static_cast<float>(kSize), 0, 1};
    const D3D12_RECT whole{0, 0, kSize, kSize};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &whole);
    D3D12_RENDER_TARGET_VIEW_DESC view{};
    view.Format = target_format_;
    view.ViewDimension = target_size.DepthOrArraySize > 1 ? D3D12_RTV_DIMENSION_TEXTURE2DARRAY : D3D12_RTV_DIMENSION_TEXTURE2D;
    if (target_size.DepthOrArraySize > 1) view.Texture2DArray.ArraySize = 1;
    const auto target = target_->GetCPUDescriptorHandleForHeapStart();
    device_->CreateRenderTargetView(image, &view, target);
    list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    constexpr float kLoud[4]{1, 0, 1, 1};
    if (flat) list->ClearRenderTargetView(target, kLoud, 0, nullptr);
    else list->DrawInstanced(3, 1, 0, 0);
    Transition(list, input, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    return true;
}

}  // namespace render
