#include "render/dense_eyes.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "DenseVS.h"
#include "DenseDifferencePS.h"
#include "DenseQuietPS.h"
#include "DenseDifferenceCS.h"
#include "DenseQuietCS.h"
#include "DenseFinishPS.h"
#include "render/eye_stops.h"
#include "render/middle_ways.h"

namespace render {
namespace {

constexpr DXGI_FORMAT kDetail = DXGI_FORMAT_R16_FLOAT;
// What the middle adds is this much stronger than DLSS made it. Fine detail then stands out as in a game that draws every pixel, and is no
// less true to it (measured on 2026-12-23: at 1 it had .89 and .77 of that strength in the two finest bands, at 1.6 far too much).
constexpr float kStrength = 1.3f;
// On the image's own pixels nothing of it is lost between two of them, and 1.3 made grass shimmer 4 to 8 % more in a slow turn. With this it is 1 to
// 4 % more, and the finest detail still 4 to 9 % (measured on 2026-12-25).
constexpr float kStrengthOnPixels = 1.2f;
constexpr auto kRead = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto kWrite = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr auto kReadBeside = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;  // by a compute list, which knows no other

struct Formats {
    DXGI_FORMAT backing, codes;  // codes: how the filter reads it, sRGB values as they are stored
    bool decode;
};
Formats FormatsOf(DXGI_FORMAT target) {
    switch (target) {
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return {DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM, true};
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return {DXGI_FORMAT_B8G8R8A8_TYPELESS, DXGI_FORMAT_B8G8R8A8_UNORM, true};
    case DXGI_FORMAT_R8G8B8A8_UNORM: return {DXGI_FORMAT_R8G8B8A8_TYPELESS, target, false};
    case DXGI_FORMAT_B8G8R8A8_UNORM: return {DXGI_FORMAT_B8G8R8A8_TYPELESS, target, false};
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return {DXGI_FORMAT_R16G16B16A16_TYPELESS, target, false};
    default: return {};
    }
}

D3D12_RESOURCE_BARRIER Change(ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    return barrier;
}

Microsoft::WRL::ComPtr<ID3D12Resource> Texture(ID3D12Device* device, UINT width, UINT height, UINT16 slices, DXGI_FORMAT format, D3D12_RESOURCE_STATES state,
                                               D3D12_RESOURCE_FLAGS use = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) {
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, width, height, slices, 1, format, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, use};
    Microsoft::WRL::ComPtr<ID3D12Resource> made;
    device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&made));
    return made;
}

D3D12_RECT Whole(UINT width, UINT height) { return {0, 0, static_cast<LONG>(width), static_cast<LONG>(height)}; }

}  // namespace

std::unique_ptr<DenseEyes> DenseEyes::Create(ID3D12Device* device, DXGI_FORMAT target, UINT width, UINT height, UINT border_x, UINT border_y,
                                             std::string& error) {
    std::unique_ptr<DenseEyes> self(new DenseEyes);
    const auto formats = FormatsOf(target);
    if (formats.backing == DXGI_FORMAT_UNKNOWN || width <= 2 * border_x || height <= 2 * border_y) {
        error = "no larger image can be made of this kind";
        return nullptr;
    }
    self->device_ = device;
    self->target_ = target, self->codes_ = formats.codes, self->decode_ = formats.decode;
    self->width_ = width, self->height_ = height, self->border_x_ = border_x, self->border_y_ = border_y;

    const D3D12_DESCRIPTOR_RANGE ranges[]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kReads, 0, 0, 0}, {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, kReads}};
    D3D12_ROOT_PARAMETER params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants = {0, 0, sizeof(Constants) / sizeof(float)};
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable = {2, ranges};
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MaxAnisotropy = 1;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    const D3D12_ROOT_SIGNATURE_DESC root{2, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    Com<ID3DBlob> binary;
    bool made = SUCCEEDED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &binary, nullptr)) &&
                SUCCEEDED(device->CreateRootSignature(0, binary->GetBufferPointer(), binary->GetBufferSize(), IID_PPV_ARGS(&self->root_)));
    D3D12_GRAPHICS_PIPELINE_STATE_DESC draw{};
    draw.pRootSignature = self->root_.Get();
    draw.VS = {DenseVS, sizeof DenseVS};
    draw.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    draw.SampleMask = UINT_MAX;
    draw.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    draw.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    draw.RasterizerState.DepthClipEnable = TRUE;
    draw.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    draw.NumRenderTargets = 1;
    draw.SampleDesc.Count = 1;
    const auto pass = [&](D3D12_SHADER_BYTECODE code, DXGI_FORMAT format, Com<ID3D12PipelineState>& to) {
        draw.PS = code;
        draw.RTVFormats[0] = format;
        return SUCCEEDED(device->CreateGraphicsPipelineState(&draw, IID_PPV_ARGS(&to)));
    };
    const D3D12_DESCRIPTOR_HEAP_DESC tables{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kTables * kTable, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE},
                                     targets{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kTargets};
    made = made && pass({DenseDifferencePS, sizeof DenseDifferencePS}, kDetail, self->difference_) &&
           pass({DenseQuietPS, sizeof DenseQuietPS}, kDetail, self->quiet_) && pass({DenseFinishPS, sizeof DenseFinishPS}, target, self->finish_) &&
           SUCCEEDED(device->CreateDescriptorHeap(&tables, IID_PPV_ARGS(&self->tables_))) &&
           SUCCEEDED(device->CreateDescriptorHeap(&targets, IID_PPV_ARGS(&self->targets_))) &&
           (self->inner_ = Texture(device, width, height, 2, formats.backing, D3D12_RESOURCE_STATE_RENDER_TARGET));
    if (!made) {
        error = "the graphics card refused the larger image";
        return nullptr;
    }
    return self;
}

D3D12_CPU_DESCRIPTOR_HANDLE DenseEyes::TargetAt(UINT index) const {
    auto at = targets_->GetCPUDescriptorHandleForHeapStart();
    at.ptr += SIZE_T{index} * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    return at;
}

void DenseEyes::Calm(Slot& slot) {
    if (slot.before[0] && ++slot.calm > kCalm) slot.before = {};
}

bool DenseEyes::Beside(bool on) {
    if (beside_ == on) return true;
    const auto has = [&](D3D12_SHADER_BYTECODE code, Com<ID3D12PipelineState>& pass) {
        const D3D12_COMPUTE_PIPELINE_STATE_DESC desc{root_.Get(), code};
        return pass || SUCCEEDED(device_->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pass)));
    };
    if (on && !(has({DenseDifferenceCS, sizeof DenseDifferenceCS}, difference_beside_) && has({DenseQuietCS, sizeof DenseQuietCS}, quiet_beside_))) return false;
    beside_ = on;
    rest_ = on ? D3D12_RESOURCE_STATE_COMMON : kRead;
    for (auto& slot : slots_) slot = {.before = std::move(slot.textures)};  // made in the other state, and made anew when they are needed
    rough_before_ = std::move(rough_);
    return true;
}

Microsoft::WRL::ComPtr<ID3D12Resource> DenseEyes::Detail(UINT width, UINT height, D3D12_RESOURCE_STATES rest) const {
    return Texture(device_.Get(), width, height, 1, kDetail, rest, beside_ ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
}

// The size changes only with what the player chose to draw at.
bool DenseEyes::Room(Slot& slot, UINT index, UINT width, UINT height) {
    Calm(slot);
    if (slot.textures[0] && slot.detail.width == width && slot.detail.height == height) return true;
    slot = {.before = std::move(slot.textures)};
    for (UINT eye = 0; eye < 2; ++eye) {
        if (!(slot.textures[eye] = Detail(width, height, rest_))) return false;
        if (!beside_) device_->CreateRenderTargetView(slot.textures[eye].Get(), nullptr, TargetAt(FirstSlot + 2 * index + eye));
        slot.detail.eyes[eye] = slot.textures[eye].Get();
    }
    slot.detail.width = width, slot.detail.height = height;
    return true;
}

D3D12_GPU_DESCRIPTOR_HANDLE DenseEyes::Table(const std::array<ID3D12Resource*, 2>& reads, int slice, ID3D12Resource* write) {
    const auto step = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto cpu = tables_->GetCPUDescriptorHandleForHeapStart();
    auto gpu = tables_->GetGPUDescriptorHandleForHeapStart();
    cpu.ptr += SIZE_T{table_} * kTable * step;
    gpu.ptr += UINT64{table_} * kTable * step;
    table_ = (table_ + 1) % kTables;
    for (auto* read : reads) {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = read ? read->GetDesc().Format : kDetail;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(read, &view, cpu);
        cpu.ptr += step;
    }
    D3D12_SHADER_RESOURCE_VIEW_DESC eyes{};
    eyes.Format = codes_;
    eyes.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    eyes.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    eyes.Texture2DArray = {0, 1, static_cast<UINT>(std::max(slice, 0)), 1, 0, 0};
    device_->CreateShaderResourceView(slice < 0 ? nullptr : inner_.Get(), &eyes, cpu);
    cpu.ptr += step;
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view{kDetail, D3D12_UAV_DIMENSION_TEXTURE2D};
    device_->CreateUnorderedAccessView(write, nullptr, &view, cpu);
    return gpu;
}

void DenseEyes::Run(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline, const Constants& constants, ID3D12Resource* read, ID3D12Resource* other,
                    ID3D12Resource* write, D3D12_RESOURCE_STATES rest, UINT width, UINT height) {
    ID3D12DescriptorHeap* heaps[]{tables_.Get()};
    const auto table = Table({read, other}, -1, write);
    auto turn = Change(write, rest, kWrite);
    list->ResourceBarrier(1, &turn);
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_.Get());
    list->SetPipelineState(pipeline);
    list->SetComputeRoot32BitConstants(0, sizeof constants / sizeof(float), &constants, 0);
    list->SetComputeRootDescriptorTable(1, table);
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    std::swap(turn.Transition.StateBefore, turn.Transition.StateAfter);
    list->ResourceBarrier(1, &turn);
}

void DenseEyes::Draw(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline, const Constants& constants,
                     const std::array<ID3D12Resource*, 2>& reads, int slice, UINT target, UINT width, UINT height, const D3D12_RECT& part) {
    const auto gpu = Table(reads, slice, nullptr);
    ID3D12DescriptorHeap* heaps[]{tables_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetGraphicsRootSignature(root_.Get());
    list->SetPipelineState(pipeline);
    list->SetGraphicsRoot32BitConstants(0, sizeof constants / sizeof(float), &constants, 0);
    list->SetGraphicsRootDescriptorTable(1, gpu);
    const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    const auto at = TargetAt(target);
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &part);
    list->OMSetRenderTargets(1, &at, FALSE, nullptr);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0);
}

const MiddleDetail* DenseEyes::Of(ID3D12GraphicsCommandList* list, const PairMiddle& pair, std::uint64_t draw, std::uint64_t other) {
    const bool stops = pair.has[0] && pair.has[1];  // of both eyes: detail in one alone would be worse than none
    if (!pair.width || !draw || !(stops || (pair.dense && pair.plain && !pair.has[0] && !pair.has[1]))) return nullptr;
    for (UINT i = 0; i < 2; ++i)
        if (slots_[i].draw == draw) return &slots_[i].detail;
    const UINT index = slots_[0].draw && slots_[0].draw == other ? 1 : 0;
    auto& slot = slots_[index];
    if (stops) {  // whoever holds the pair holds them too
        Calm(slot);
        if (slot.textures[0]) slot = {.before = std::move(slot.textures)};
        slot.detail = {{pair.stops[0].Get(), pair.stops[1].Get()}, pair.width, pair.height, pair.place, kMostStops};
        slot.draw = draw;
        return &slot.detail;
    }
    const bool same = rough_ && rough_->GetDesc().Width == pair.width && rough_->GetDesc().Height == pair.height;
    if (!same) {
        rough_before_ = std::move(rough_);
        if (!(rough_ = Detail(pair.width, pair.height, beside_ ? kReadBeside : kRead))) return nullptr;
        if (!beside_) device_->CreateRenderTargetView(rough_.Get(), nullptr, TargetAt(Rough));
    }
    if (!Room(slot, index, pair.width, pair.height)) return nullptr;
    slot.draw = draw;
    slot.detail.place = pair.place;
    slot.detail.unit = 1;
    Constants constants{};
    constants.size[0] = static_cast<float>(pair.width), constants.size[1] = static_cast<float>(pair.height);
    constants.plain[0] = static_cast<float>(pair.plain_width), constants.plain[1] = static_cast<float>(pair.plain_height);
    const auto part = Whole(pair.width, pair.height);
    for (UINT eye = 0; eye < 2; ++eye) {
        constants.place = pair.inside[eye];
        constants.eye = static_cast<float>(eye);
        auto* const plants = pair.less[eye] > 0 ? pair.plants.Get() : nullptr;
        constants.decode = plants ? pair.less[eye] : 0;
        constants.window = pair.plants_at[eye];
        if (beside_) {
            Run(list, difference_beside_.Get(), constants, pair.dense.Get(), pair.plain.Get(), rough_.Get(), kReadBeside, pair.width, pair.height);
            Run(list, quiet_beside_.Get(), constants, rough_.Get(), plants, slot.detail.eyes[eye], rest_, pair.width, pair.height);
            continue;
        }
        auto turn = Change(rough_.Get(), kRead, D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(1, &turn);
        Draw(list, difference_.Get(), constants, {pair.dense.Get(), pair.plain.Get()}, -1, Rough, pair.width, pair.height, part);
        D3D12_RESOURCE_BARRIER next[]{Change(rough_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, kRead),
                                      Change(slot.detail.eyes[eye], kRead, D3D12_RESOURCE_STATE_RENDER_TARGET)};
        list->ResourceBarrier(2, next);
        Draw(list, quiet_.Get(), constants, {rough_.Get(), plants}, -1, FirstSlot + 2 * index + eye, pair.width, pair.height, part);
        turn = Change(slot.detail.eyes[eye], D3D12_RESOURCE_STATE_RENDER_TARGET, kRead);
        list->ResourceBarrier(1, &turn);
    }
    return &slot.detail;
}

const MiddleDetail* DenseEyes::Between(const MiddleDetail& before, const MiddleDetail& newest) {
    if (before.width != newest.width || before.height != newest.height || before.unit != newest.unit) return nullptr;  // (the places may differ by a block of the game's)
    if (!Room(slots_[2], 2, newest.width, newest.height)) return nullptr;
    slots_[2].detail.place = newest.place;
    slots_[2].detail.unit = newest.unit;
    return &slots_[2].detail;
}

DenseEyes::OnImage DenseEyes::Image() const {
    return {{static_cast<float>((width_ - 2 * border_x_) * grown_[0]), static_cast<float>((height_ - 2 * border_y_) * grown_[1])},
            {static_cast<float>(border_x_ * grown_[0]), static_cast<float>(border_y_ * grown_[1])}};
}

std::optional<std::array<float, 4>> DenseEyes::Placed(const std::array<float, 4>& place, UINT width, UINT height, UINT eye) const {
    if (!MiddleWays::OnPixels(eye)) return {};
    const auto image = Image();
    return OnWholePixels(place, {static_cast<float>(width), static_cast<float>(height)}, image.size, image.border);
}

bool PixelForPixel(const std::array<float, 4>& place, const std::array<float, 2>& size, const std::array<float, 2>& image, const std::array<float, 2>& border) {
    for (std::size_t way = 0; way < 2; ++way) {
        const float start = border[way] + place[way] * image[way];
        if (std::abs(place[way + 2] * image[way] - size[way]) > .05f || std::abs(start - std::round(start)) > .05f) return false;
    }
    return true;
}

std::optional<std::array<float, 4>> OnWholePixels(const std::array<float, 4>& place, const std::array<float, 2>& size, const std::array<float, 2>& image, const std::array<float, 2>& border) {
    if (std::max(place[2], place[3]) > .75f) return {};
    auto out = place;
    for (std::size_t way = 0; way < 2; ++way) {
        const float has = place[way + 2] * image[way], start = border[way] + place[way] * image[way] + (has - size[way]) / 2, whole = std::round(start);
        if (std::abs(has - size[way]) >= 1 || std::abs(whole - start) > .34f) return {};
        out[way] = (whole - border[way]) / image[way];
        out[way + 2] = size[way] / image[way];
    }
    return out;
}

std::array<float, 4> Aligned(const std::array<float, 4>& window, const std::array<float, 4>& place, float width, float height) {
    auto out = window;
    for (std::size_t way = 0; way < 2; ++way) {
        const float pixels = (way ? height : width) / window[way + 2];  // of the image, for the whole eye
        const float low = place[way] - window[way], high = low + place[way + 2] - window[way + 2];
        if (std::max(std::abs(low), std::abs(high)) * pixels < 1) out[way] = place[way], out[way + 2] = place[way + 2];
    }
    return out;
}

bool DenseEyes::Finish(ID3D12GraphicsCommandList* list, ID3D12Resource* image, const MiddleDetail* detail, const std::array<xr::BorderPart, 2>& around,
                       std::string& error, const EyeWindows& window) {
    const auto desc = image ? image->GetDesc() : D3D12_RESOURCE_DESC{};
    if (!image || desc.Width < width_ || desc.Height < height_ || desc.DepthOrArraySize != 2) {
        error = "the headset did not supply the larger image";
        return false;
    }
    auto turn = Change(inner_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, kRead);
    list->ResourceBarrier(1, &turn);
    const auto width = static_cast<UINT>(desc.Width), height = desc.Height;
    const double across = static_cast<double>(width) / width_, down = static_cast<double>(height) / height_;
    grown_ = {across, down};
    const auto on = Image();
    for (UINT eye = 0; eye < 2; ++eye) {
        D3D12_RENDER_TARGET_VIEW_DESC view{};
        view.Format = target_;
        view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
        view.Texture2DArray.FirstArraySlice = eye;
        view.Texture2DArray.ArraySize = 1;
        device_->CreateRenderTargetView(image, &view, TargetAt(Slices + eye));
        // A pixel more than is seen: the filter of the headset reads it.
        const auto& seen = around[eye];
        const auto from = [](UINT border, UINT part, double scale) { return static_cast<LONG>(std::floor((border - std::min(border, part + 1)) * scale)); };
        const auto to = [](UINT size, UINT border, UINT part, double scale) { return static_cast<LONG>(std::ceil((size - border + std::min(border, part + 1)) * scale)); };
        const D3D12_RECT part{from(border_x_, seen.left, across), from(border_y_, seen.top, down), to(width_, border_x_, seen.right, across),
                              to(height_, border_y_, seen.bottom, down)};
        constexpr float kBlack[4]{0, 0, 0, 1};
        if (border_x_ || border_y_) list->ClearRenderTargetView(TargetAt(Slices + eye), kBlack, 0, nullptr);
        // The image less its border, for that is what the window fills.
        const auto shown = detail && detail->eyes[eye] ? Aligned(window[eye], detail->place[eye], on.size[0], on.size[1]) : window[eye];
        const bool all = shown == std::array<float, 4>{0, 0, 1, 1};
        std::optional<std::array<float, 4>> exact;
        if (detail && all) exact = Placed(detail->place[eye], detail->width, detail->height, eye);
        const bool same = MiddleWays::Lean() && detail && all &&
                          PixelForPixel(exact ? *exact : detail->place[eye], {static_cast<float>(detail->width), static_cast<float>(detail->height)}, on.size, on.border);
        const float asked = MiddleWays::Of(MiddleWays::strength, eye), strength = asked > 0 ? asked : exact ? kStrengthOnPixels : kStrength;
        const float amount = detail && detail->eyes[eye] ? strength * detail->unit : 0;
        const Constants constants{exact ? *exact : detail ? detail->place[eye] : std::array<float, 4>{0, 0, 1, 1},
                                  {static_cast<float>(detail ? detail->width : 1), static_cast<float>(detail ? detail->height : 1)},
                                  {static_cast<float>(width_), static_cast<float>(height_)}, {static_cast<float>(width), static_cast<float>(height)},
                                  {static_cast<float>(border_x_), static_cast<float>(border_y_)},
                                  {static_cast<float>(width_ - 2 * border_x_), static_cast<float>(height_ - 2 * border_y_)},
                                  static_cast<float>(eye), decode_ ? 1.f : 0.f, amount, same ? 1.f : 0.f, {}, shown};
        Draw(list, finish_.Get(), constants, {nullptr, detail ? detail->eyes[eye] : nullptr}, static_cast<int>(eye), Slices + eye, width, height, part);
    }
    std::swap(turn.Transition.StateBefore, turn.Transition.StateAfter);
    list->ResourceBarrier(1, &turn);
    return true;
}

}  // namespace render
