#include "render/sbs_blit.h"

#include "StereoVS.h"
#include "StereoPS.h"
#include "StereoDetailPS.h"
#include "MagazineVS.h"
#include "MagazinePS.h"

#include <algorithm>
#include <cmath>

#include "xr/convert.h"
#include "xr/session.h"

namespace render {
namespace {

using Microsoft::WRL::ComPtr;

bool Supports(ID3D12Device* device, DXGI_FORMAT format, D3D12_FORMAT_SUPPORT1 capability) {
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support{};
    support.Format = format;
    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof support)) &&
           (support.Support1 & capability) == capability;
}

DXGI_FORMAT ViewFormat(DXGI_FORMAT format, SbsTransfer transfer) {
    if (transfer == SbsTransfer::Pq2020 && format != DXGI_FORMAT_R10G10B10A2_UNORM) return DXGI_FORMAT_UNKNOWN;
    const bool srgb = transfer == SbsTransfer::Srgb;
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return srgb ? DXGI_FORMAT_B8G8R8A8_UNORM_SRGB : DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return srgb ? format : DXGI_FORMAT_UNKNOWN;
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM: return srgb ? DXGI_FORMAT_UNKNOWN : format;
    case DXGI_FORMAT_R10G10B10A2_UNORM: return format;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

DXGI_FORMAT CompatibleBacking(DXGI_FORMAT target) {
    switch (target) {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_TYPELESS;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_TYPELESS;
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return DXGI_FORMAT_R16G16B16A16_TYPELESS;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

bool SameDevice(ID3D12Device* device, ID3D12Resource* resource) {
    ComPtr<IUnknown> wanted, actual;
    return SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&wanted))) &&
           SUCCEEDED(resource->GetDevice(IID_PPV_ARGS(&actual))) && wanted.Get() == actual.Get();
}

struct Constants {
    UINT eye_width, source_height, width, height, start, image_width, decode;
    float light, detail_gain, middle_x, middle_y, middle_scale, origin_x, origin_y, border;
};
constexpr UINT kConstants = sizeof(Constants) / sizeof(UINT);

struct Place {
    float x, y, scale;
};
// Straight ahead in a picture of this field, in pixels, and the tangents of the view in one of them.
Place MiddleOf(const XrFovf& fov, UINT width, UINT height) {
    const float l = std::tan(fov.angleLeft), r = std::tan(fov.angleRight), b = std::tan(fov.angleDown), t = std::tan(fov.angleUp);
    if (!(l < 0 && r > 0 && b < 0 && t > 0 && std::isfinite(r - l + t - b))) return {};
    return {-l / (r - l) * width, t / (t - b) * height, (r - l) / width};
}

struct Model {
    core::Vec3 center;
    float spare;
    core::Quat rotation;
    float sx, sy, ox, oy;
    core::Vec3 extent;
    float bare;
    core::Vec3 light;
};
constexpr UINT kModel = sizeof(Model) / sizeof(UINT);
static_assert(kModel == 19 && kModel >= kConstants);

void DrawMagazines(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline, const MagazineView& view, UINT index, SbsCopy* recorded) {
    if (!view.items.pickup || !view.eyes.poses) return;
    // Match HeadCenter and the game's parallel cameras, including a zero separation diagnostic pair.
    const auto left = xr::ToCore((*view.eyes.poses)[0]), right = xr::ToCore((*view.eyes.poses)[1]);
    const auto head = (left.position + right.position) * .5f;
    const auto inverse = core::Conjugate(core::Between(left.orientation, right.orientation, .5f));
    const float half = view.separation == 0 ? 0 : std::max(view.separation, .0001f) * .5f;
    const auto fov = view.eyes.fov[index];
    const float l = std::tan(fov.angleLeft), r = std::tan(fov.angleRight);
    const float b = std::tan(fov.angleDown), t = std::tan(fov.angleUp);
    if (!(r > l && t > b && std::isfinite(r + l + t + b))) return;
    const auto size = view.items.long_gun ? core::Vec3{.017f,.086f,.036f} : core::Vec3{.013f,.061f,.021f};
    Model models[2]{};
    UINT count = 0;
    auto place = [&](const std::optional<core::Pose>& prop, float fresh) {
        if (!prop) return;
        auto center = core::Rotate(inverse, prop->position - head);
        center.x += index ? -half : half;
        const auto q = core::Multiply(inverse, prop->orientation);
        if (!(center.z < -.14f && std::isfinite(core::Length(center)) &&
              std::abs(q.w*q.w + q.x*q.x + q.y*q.y + q.z*q.z - 1) < .01f)) return;
        const auto light = core::Rotate(core::Conjugate(prop->orientation), {-.39f,.8f,.45f});
        models[count++] = {center, fresh, q, 2/(r-l), 2/(t-b), (r+l)/(r-l), (t+b)/(t-b), size, view.bare ? 1.f : 0.f, light};
    };
    place(view.items.empty, 0);
    place(view.items.fresh, 1);
    if (!count) return;
    if (count == 2 && models[1].center.z < models[0].center.z) std::swap(models[0], models[1]);
    list->SetPipelineState(pipeline);
    for (UINT i = 0; i < count; ++i) {
        list->SetGraphicsRoot32BitConstants(1, kModel, &models[i], 0);
        if (recorded) (models[i].spare ? recorded->fresh_eyes : recorded->empty_eyes) |= 1u << index;
        list->DrawInstanced(192, 1, 0, 0);  // 3 rings of 8 quads and two octagonal caps
    }
}

void Transition(ID3D12GraphicsCommandList* list, ID3D12Resource* texture,
                D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {texture, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list->ResourceBarrier(1, &barrier);
}

}  // namespace

std::optional<SbsTransfer> SbsTransferForColorSpace(DXGI_COLOR_SPACE_TYPE space) {
    switch (space) {
    case DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709: return SbsTransfer::Srgb;
    case DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709: return SbsTransfer::Linear;
    case DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020: return SbsTransfer::Pq2020;
    default: return {};
    }
}

static std::optional<SbsLayout> DescribeViews(const D3D12_RESOURCE_DESC& source, SbsTransfer transfer, UINT views) {
    const auto view = ViewFormat(source.Format, transfer);
    if (view == DXGI_FORMAT_UNKNOWN || source.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
        source.Width < views || source.Width % views || !source.Height ||
        source.Width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || source.Height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
        source.DepthOrArraySize != 1 || source.MipLevels != 1 || source.SampleDesc.Count != 1 || source.SampleDesc.Quality ||
        (source.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)) return {};
    SbsDecode decode = SbsDecode::Hardware;
    if (transfer == SbsTransfer::Pq2020) decode = SbsDecode::Pq2020;
    else if (source.Format == DXGI_FORMAT_R10G10B10A2_UNORM && transfer == SbsTransfer::Srgb) decode = SbsDecode::Srgb;
    return SbsLayout{view, static_cast<UINT>(source.Width / views), source.Height, decode};
}

std::optional<SbsLayout> DescribeSbs(const D3D12_RESOURCE_DESC& source, SbsTransfer transfer) {
    return DescribeViews(source, transfer, 2);
}

std::unique_ptr<SbsBlit> SbsBlit::Create(ID3D12Device* device, DXGI_FORMAT target_format, UINT eye_width, UINT eye_height,
                                        std::string& error) {
    if (!device || !eye_width || !eye_height || eye_width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
        eye_height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || CompatibleBacking(target_format) == DXGI_FORMAT_UNKNOWN ||
        !Supports(device, target_format, D3D12_FORMAT_SUPPORT1_RENDER_TARGET)) {
        error = "unsupported SBS eye extent or output format";
        return nullptr;
    }
    std::unique_ptr<SbsBlit> blit(new SbsBlit);
    blit->device_ = device;
    blit->target_format_ = target_format;
    blit->eye_width_ = eye_width;
    blit->eye_height_ = eye_height;
    const D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
    D3D12_ROOT_PARAMETER params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[0].DescriptorTable = {1, &range};
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[1].Constants = {0, 0, kModel};
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MaxAnisotropy = 1;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    const D3D12_ROOT_SIGNATURE_DESC root{2, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> binary;
    if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &binary, nullptr)) ||
        FAILED(device->CreateRootSignature(0, binary->GetBufferPointer(), binary->GetBufferSize(), IID_PPV_ARGS(&blit->root_)))) {
        error = "the device did not create the SBS root signature";
        return nullptr;
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
    pipeline.pRootSignature = blit->root_.Get();
    pipeline.VS = {StereoVS, sizeof StereoVS};
    pipeline.PS = {StereoPS, sizeof StereoPS};
    pipeline.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pipeline.SampleMask = UINT_MAX;
    pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pipeline.RasterizerState.DepthClipEnable = TRUE;
    pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pipeline.NumRenderTargets = 1;
    pipeline.RTVFormats[0] = target_format;
    pipeline.SampleDesc.Count = 1;
    const D3D12_DESCRIPTOR_HEAP_DESC targets{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2};
    if (FAILED(device->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&blit->pipeline_))) ||
        FAILED(device->CreateDescriptorHeap(&targets, IID_PPV_ARGS(&blit->targets_)))) {
        error = "the device did not create the SBS pipeline or render targets";
        return nullptr;
    }
    // Specialize the common 1:1 SDR path. Keep the general pipeline available on every device.
    pipeline.PS = {StereoDetailPS, sizeof StereoDetailPS};
    device->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&blit->srgb_detail_));
    // A driver refusing the optional prop must not take the eye blit down with it.
    pipeline.VS = {MagazineVS, sizeof MagazineVS};
    pipeline.PS = {MagazinePS, sizeof MagazinePS};
    pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
    pipeline.RasterizerState.FrontCounterClockwise = TRUE;
    device->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&blit->magazine_));
    return blit;
}

std::unique_ptr<SbsSource> SbsBlit::Bind(ID3D12Resource* source, SbsTransfer transfer, std::string& error) const {
    return BindViews(source, transfer, 2, error);
}

std::unique_ptr<SbsSource> SbsBlit::BindPlane(ID3D12Resource* source, SbsTransfer transfer, std::string& error) const {
    return BindViews(source, transfer, 1, error);
}

std::unique_ptr<SbsSource> SbsBlit::BindViews(ID3D12Resource* source, SbsTransfer transfer, UINT views, std::string& error) const {
    const auto description = source ? source->GetDesc() : D3D12_RESOURCE_DESC{};
    auto layout = DescribeViews(description, transfer, views);
    if (layout && views == 2 && layout->eye_width == eye_width_ && layout->height == eye_height_ && transfer == SbsTransfer::Srgb) {
        // The exact stereo path measures detail in source code values. The typeless 8-bit copies can supply those
        // values like R10 does. Keep hardware decoding for resampled or mono sources and fully typed sRGB views.
        const auto raw = ViewFormat(description.Format, SbsTransfer::Linear);
        if (raw != DXGI_FORMAT_UNKNOWN) {
            layout->view_format = raw;
            layout->decode = SbsDecode::Srgb;
        }
    }
    if (!layout || !SameDevice(device_.Get(), source) ||
        !Supports(device_.Get(), layout->view_format, D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE)) {
        error = "the capture format and color space are not supported on this device";
        return nullptr;
    }

    std::unique_ptr<SbsSource> bound(new SbsSource);
    bound->layout_ = *layout;
    bound->views_count_ = views;
    bound->texture_ = source;
    const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (FAILED(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&bound->views_)))) {
        error = "the device did not create the SBS source view heap";
        return nullptr;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = layout->view_format;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = 1;
    device_->CreateShaderResourceView(source, &view, bound->views_->GetCPUDescriptorHandleForHeapStart());
    return bound;
}

bool SbsBlit::Record(ID3D12GraphicsCommandList* list, const SbsSource& source, ID3D12Resource* eyes,
                     std::string& error, float light, float sharpness_percent, const MagazineView* magazines, SbsCopy* recorded,
                     const xr::DrawnEyes* drawn, const std::array<xr::BorderPart, 2>* around, bool scope) const {
    if (recorded) *recorded = {};
    // 0.6 at the usual 65 % is the gain that brings a stretched picture nearest to one drawn at the size it is shown at.
    // More than that hardens grass into pixels. The bounds in the shader hold at every setting.
    const float percent = std::isfinite(sharpness_percent) ? std::clamp(sharpness_percent, 0.f, 100.f) : 65.f;
    const float detail_gain = .6f * (percent / 65.f);
    if (!eyes || !list || !SameDevice(device_.Get(), eyes) || !SameDevice(device_.Get(), source.texture_.Get())) {
        error = "the source and OpenXR image must be on the SBS device";
        return false;
    }
    const auto image = eyes->GetDesc();
    if (image.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || image.Width < eye_width_ || image.Height < eye_height_ ||
        image.DepthOrArraySize != 2 || image.MipLevels != 1 || image.SampleDesc.Count != 1 || image.SampleDesc.Quality ||
        (image.Format != target_format_ && image.Format != CompatibleBacking(target_format_)) ||
        !(image.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET)) {
        error = "the headset did not supply the expected two-slice color image";
        return false;
    }

    auto* input = source.texture_.Get();
    Transition(list, input, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    ID3D12DescriptorHeap* shaders[]{source.views_.Get()};
    list->SetDescriptorHeaps(1, shaders);
    list->SetGraphicsRootSignature(root_.Get());
    list->SetGraphicsRootDescriptorTable(0, source.views_->GetGPUDescriptorHandleForHeapStart());
    const bool detail = srgb_detail_ && source.views_count_ == 2 && source.layout_.decode == SbsDecode::Srgb &&
                        source.layout_.eye_width == eye_width_ && source.layout_.height == eye_height_ && detail_gain > 0;
    auto* pipeline = detail ? srgb_detail_.Get() : pipeline_.Get();
    list->SetPipelineState(pipeline);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const UINT width = eye_width_, height = eye_height_;
    const UINT x = (static_cast<UINT>(image.Width) - width) / 2, y = (image.Height - height) / 2;
    const D3D12_VIEWPORT inside{static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height), 0, 1};
    const D3D12_VIEWPORT whole{0, 0, static_cast<float>(image.Width), static_cast<float>(image.Height), 0, 1};
    const LONG left = x, top = y, right = x + width, bottom = y + height;
    const D3D12_RECT middle_part{left, top, right, bottom};
    const double colour = border ? border->load() : 1;
    list->RSSetViewports(1, &inside);
    list->RSSetScissorRects(1, &middle_part);
    if (recorded) *recorded = {source.layout_, width, height, source.views_count_};
    auto target = targets_->GetCPUDescriptorHandleForHeapStart();
    for (UINT eye = 0; eye < source.views_count_; ++eye) {
        D3D12_RENDER_TARGET_VIEW_DESC rtv{};
        rtv.Format = target_format_;
        rtv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
        rtv.Texture2DArray.FirstArraySlice = eye;
        rtv.Texture2DArray.ArraySize = 1;
        device_->CreateRenderTargetView(eyes, &rtv, target);
        list->OMSetRenderTargets(1, &target, FALSE, nullptr);
        constexpr float kBlack[4]{0, 0, 0, 1};
        if (x || y) list->ClearRenderTargetView(target, kBlack, 0, nullptr);
        const auto middle = drawn && drawn->poses ? MiddleOf(drawn->fov[eye], width, height) : Place{};
        const Constants mapping{source.layout_.eye_width, source.layout_.height, width, height,
                                (scope ? source.views_count_ - 1 : eye) * source.layout_.eye_width,
                                source.views_count_ * source.layout_.eye_width,
                                static_cast<UINT>(source.layout_.decode), light, detail_gain, middle.x, middle.y, middle.scale,
                                static_cast<float>(x), static_cast<float>(y), static_cast<float>(colour)};
        list->SetGraphicsRoot32BitConstants(1, kConstants, &mapping, 0);
        list->DrawInstanced(3, 1, 0, 0);
        if (magazines && magazine_ && source.views_count_ == 2 && light == 1) {
            DrawMagazines(list, magazine_.Get(), *magazines, eye, recorded);
            list->SetPipelineState(pipeline);
        }
        // A flat picture is shown without its border, and a headset may still mix in what stands right beside it.
        auto part = source.views_count_ == 1 ? xr::BorderPart{2, 2, 2, 2} : scope ? xr::BorderPart{} : around ? (*around)[eye] : xr::BorderPart{x, y, x, y};
        part = {std::min(part.left, x), std::min(part.top, y), std::min(part.right, x), std::min(part.bottom, y)};
        if (part.any() && colour >= .5) {
            const LONG from = left - static_cast<LONG>(part.left), to = right + static_cast<LONG>(part.right);
            const LONG above = top - static_cast<LONG>(part.top), below = bottom + static_cast<LONG>(part.bottom);
            const D3D12_RECT strips[]{{from, above, to, top}, {from, bottom, to, below}, {from, top, left, bottom}, {right, top, to, bottom}};
            list->SetPipelineState(pipeline_.Get());
            list->SetGraphicsRoot32BitConstants(1, kConstants, &mapping, 0);
            list->RSSetViewports(1, &whole);
            for (const auto& strip : strips) {
                if (strip.left == strip.right || strip.top == strip.bottom) continue;
                list->RSSetScissorRects(1, &strip);
                list->DrawInstanced(3, 1, 0, 0);
            }
            list->SetPipelineState(pipeline);
            list->RSSetViewports(1, &inside);
            list->RSSetScissorRects(1, &middle_part);
        }
        target.ptr += device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    }
    Transition(list, input, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    if (recorded && recorded->PixelMatched()) recorded->detail_percent = percent;
    return true;
}

}  // namespace render
