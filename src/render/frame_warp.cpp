#include "render/frame_warp.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "render/card_steps.h"
#include "render/keep_on_card.h"
#include "WarpVS.h"
#include "WarpMotionPS.h"
#include "WarpBlendPS.h"
#include "WarpDetailPS.h"
#include "WarpBlendToldPS.h"
#include "WarpDetailToldPS.h"
#include "WarpMotionCS.h"
#include "WarpBlendCS.h"
#include "WarpDetailCS.h"
#include "WarpClearCS.h"
#include "WarpCurveCS.h"
#include "WarpMarkCS.h"
#include "WarpSplatCS.h"
#include "WarpFlowCS.h"
#include "WarpSplatBeforeCS.h"
#include "WarpLightCS.h"
#include "WarpLightTellCS.h"
#include "WarpPlanCS.h"

namespace render {
namespace {

constexpr DXGI_FORMAT kField = DXGI_FORMAT_R16G16B16A16_FLOAT, kWord = DXGI_FORMAT_R32_UINT;
constexpr auto kRead = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto kWrite = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
// A quarter of the picture in one pair. Both ends are known, so nothing is guessed that far.
constexpr float kMostMotion = .25f;

DXGI_FORMAT Plain(DXGI_FORMAT picture) {
    switch (picture) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_UNORM: return picture;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

D3D12_RESOURCE_BARRIER Change(ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    return barrier;
}

D3D12_RESOURCE_BARRIER After(ID3D12Resource* written) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = written;
    return barrier;
}

void Send(ID3D12GraphicsCommandList* list, std::vector<D3D12_RESOURCE_BARRIER>& barriers) {
    if (!barriers.empty()) list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    barriers.clear();
}

Microsoft::WRL::ComPtr<ID3D12Resource> Texture(ID3D12Device* device, UINT width, UINT height, DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags,
                                               D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, width, height, 1, 1, format, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, flags};
    Microsoft::WRL::ComPtr<ID3D12Resource> made;
    device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&made));
    KeepOnCard(made.Get());
    return made;
}

// As warp_views.hlsl reads it. `went`: his neck, since the pair before or since the picture. `came`: the eye, since the pair before.
std::array<std::array<float, 4>, 4> Packed(const WarpBody& body, const std::array<float, 3>& went, const std::array<float, 3>& came) {
    const auto with = [](const std::array<float, 3>& at, float w) { return std::array{at[0], at[1], at[2], w}; };
    return {with(body.hands[0], came[0]), with(body.hands[1], came[1]), with(body.chest, came[2]), with(went, static_cast<float>(body.carries[0] + 2 * body.carries[1]))};
}

// How many metres the camera went into the view since the pair before. Its last row says how much further than now a thing was, for each 1 of depth.
float Ridden(const WarpEye& view) {
    if (FrameWarp::ride && *FrameWarp::ride == 0) return 0;
    const float metres = view.camera[11] * view.near_plane;
    return std::isfinite(metres) && std::abs(metres) < 5 ? metres : 0;  // (a cut is no ride)
}

// ... and what stands where the field has the camera and the scale of the game's motion: how far the eye goes on, and how the hands went.
std::array<float, 12> HandsAnd(const std::array<float, 3>& later, const WarpBody& body) {
    const auto &left = body.hands_way[0], &right = body.hands_way[1], &turn = body.hands_turn[0];
    return {later[0], later[1], later[2], left[0], left[1], left[2], right[0], right[1], right[2], turn[0], turn[1], turn[2]};
}

// ... and what stands where the field has the size that the game drew: where the fingers of each hand point, to a thousandth, as a whole number that a float
// holds exactly. 0: not known. (Fingers in warp_hands.hlsl)
float Fingers(const std::array<float, 3>& at) {
    if (at == std::array<float, 3>{}) return 0;
    const auto part = [](float x) { return std::round((std::clamp(x, -1.f, 1.f) + 1) * 1023); };
    return 1 + part(at[0]) + 2048 * part(at[1]) + (at[2] < 0 ? 4194304.f : 0.f);
}

// Not every card writes every kind of picture from a compute shader.
bool Writes(ID3D12Device* device, DXGI_FORMAT format) {
    D3D12_FEATURE_DATA_FORMAT_SUPPORT can{format};
    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &can, sizeof can)) && (can.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE);
}

}  // namespace

bool FrameWarp::MakeRoot() {
    const D3D12_DESCRIPTOR_RANGE ranges[]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kReads, 0, 0, 0}, {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, kWrites, 2, 0, kReads}};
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
    const D3D12_ROOT_SIGNATURE_DESC desc{2, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    Com<ID3DBlob> binary;
    return SUCCEEDED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &binary, nullptr)) &&
           SUCCEEDED(device_->CreateRootSignature(0, binary->GetBufferPointer(), binary->GetBufferSize(), IID_PPV_ARGS(&root_)));
}

std::unique_ptr<FrameWarp> FrameWarp::Create(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT picture, UINT width, UINT height,
                                             std::string& error, double most_field) {
    std::unique_ptr<FrameWarp> warp(new FrameWarp);
    warp->most_field_ = most_field;
    warp->device_ = device;
    warp->beside_ = queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_COMPUTE;
    warp->read_ = warp->beside_ ? D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE : kRead;
    warp->target_ = warp->beside_ ? kWrite : D3D12_RESOURCE_STATE_RENDER_TARGET;
    warp->view_ = Plain(picture);
    warp->width_ = width / 2;
    warp->height_ = height;
    if (warp->view_ == DXGI_FORMAT_UNKNOWN || width < 128 || width % 2 || height < 64) {
        error = "no frames can be made from pictures of this kind";
        return nullptr;
    }
    if (warp->beside_ && !Writes(device, warp->view_)) {
        error = "no compute pass can write pictures of this kind";
        return nullptr;
    }
    bool made = warp->MakeRoot();
    D3D12_GRAPHICS_PIPELINE_STATE_DESC draw{};
    draw.pRootSignature = warp->root_.Get();
    draw.VS = {WarpVS, sizeof WarpVS};
    draw.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    draw.SampleMask = UINT_MAX;
    draw.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    draw.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    draw.RasterizerState.DepthClipEnable = TRUE;
    draw.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    draw.NumRenderTargets = 1;
    draw.SampleDesc.Count = 1;
    const auto either = [&](D3D12_SHADER_BYTECODE pixel, D3D12_SHADER_BYTECODE compute, DXGI_FORMAT format, Com<ID3D12PipelineState>& to) {
        const D3D12_COMPUTE_PIPELINE_STATE_DESC run{warp->root_.Get(), compute};
        draw.PS = pixel;
        draw.RTVFormats[0] = format;
        return SUCCEEDED(warp->beside_ ? device->CreateComputePipelineState(&run, IID_PPV_ARGS(&to))
                                       : device->CreateGraphicsPipelineState(&draw, IID_PPV_ARGS(&to)));
    };
    made = made && either({WarpMotionPS, sizeof WarpMotionPS}, {WarpMotionCS, sizeof WarpMotionCS}, kField, warp->motion_) &&
           either({WarpBlendPS, sizeof WarpBlendPS}, {WarpBlendCS, sizeof WarpBlendCS}, warp->view_, warp->blend_) &&
           either({WarpDetailPS, sizeof WarpDetailPS}, {WarpDetailCS, sizeof WarpDetailCS}, DXGI_FORMAT_R16_FLOAT, warp->detail_);
    if (!warp->beside_) made = made && either({WarpBlendToldPS, sizeof WarpBlendToldPS}, {}, warp->view_, warp->blend_told_) &&
                               either({WarpDetailToldPS, sizeof WarpDetailToldPS}, {}, DXGI_FORMAT_R16_FLOAT, warp->detail_told_);
    const D3D12_SHADER_BYTECODE code[kPasses]{{WarpClearCS, sizeof WarpClearCS}, {WarpCurveCS, sizeof WarpCurveCS}, {WarpMarkCS, sizeof WarpMarkCS},
                                              {WarpFlowCS, sizeof WarpFlowCS}, {WarpSplatCS, sizeof WarpSplatCS},
                                              {WarpSplatBeforeCS, sizeof WarpSplatBeforeCS}, {WarpPlanCS, sizeof WarpPlanCS},
                                              {WarpLightCS, sizeof WarpLightCS}, {WarpLightTellCS, sizeof WarpLightTellCS}};
    for (int i = 0; i < kPasses; ++i) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC pass{};
        pass.pRootSignature = warp->root_.Get();
        pass.CS = code[i];
        made = made && SUCCEEDED(device->CreateComputePipelineState(&pass, IID_PPV_ARGS(&warp->passes_[i])));
    }
    const D3D12_DESCRIPTOR_HEAP_DESC tables{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kTables * kTable, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE},
                                     targets{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 7};
    made = made && SUCCEEDED(device->CreateDescriptorHeap(&tables, IID_PPV_ARGS(&warp->tables_))) &&
           SUCCEEDED(device->CreateDescriptorHeap(&targets, IID_PPV_ARGS(&warp->targets_)));
    if (made) {
        warp->made_ = Texture(device, width, height, picture, warp->Drawable(), D3D12_RESOURCE_STATE_COPY_DEST);
        made = warp->made_ != nullptr;
    }
    if (!made) {
        error = "the graphics card refused what makes the frames in between";
        return nullptr;
    }
    const D3D12_RENDER_TARGET_VIEW_DESC target{warp->view_, D3D12_RTV_DIMENSION_TEXTURE2D};
    if (!warp->beside_) device->CreateRenderTargetView(warp->made_.Get(), &target, warp->Target(4));

    // The clock is only for the report.
    const D3D12_QUERY_HEAP_DESC clock{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2 * kTimes, 0};
    const D3D12_HEAP_PROPERTIES readback{D3D12_HEAP_TYPE_READBACK};
    const D3D12_RESOURCE_DESC times{D3D12_RESOURCE_DIMENSION_BUFFER, 0, 2 * kTimes * sizeof(UINT64), 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                                    D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    if (FAILED(queue->GetTimestampFrequency(&warp->ticks_)) || FAILED(device->CreateQueryHeap(&clock, IID_PPV_ARGS(&warp->clock_))) ||
        FAILED(device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &times, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                               IID_PPV_ARGS(&warp->times_)))) warp->clock_.Reset();
    return warp;
}

D3D12_CPU_DESCRIPTOR_HANDLE FrameWarp::Target(UINT index) const {
    auto target = targets_->GetCPUDescriptorHandleForHeapStart();
    target.ptr += SIZE_T{index} * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    return target;
}

// Another size than Fits takes needs a new FrameWarp.
bool FrameWarp::Room(const PairMotion& pair) {
    const UINT drawn_width = pair.width, drawn_height = pair.height;
    if (!Fits(pair)) return false;
    if (std::exchange(drawn_width_, drawn_width)) {
        drawn_height_ = drawn_height;
        return true;
    }
    const double less = std::min(1., most_field_ * width_ / drawn_width);
    const auto width = static_cast<UINT>(std::lround(drawn_width * less)), height = static_cast<UINT>(std::lround(drawn_height * less));
    bool made = true;
    for (UINT i = 0; i < 4; ++i) {
        auto& field = fields_[i / 2].eyes[i % 2];
        made = made && (field = Texture(device_.Get(), width, height, kField, Drawable(), read_));
        const D3D12_RENDER_TARGET_VIEW_DESC target{kField, D3D12_RTV_DIMENSION_TEXTURE2D};
        if (made && !beside_) device_->CreateRenderTargetView(field.Get(), &target, Target(i));
    }
    for (auto& eye : scratch_) for (int i = 0; i < kScratch; ++i) {  // (iclear empties Landed: new memory may hold anything)
        made = made && (eye[i] = Texture(device_.Get(), width, height, i == Moved || i == Placed ? kField : kWord,
                                         D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, i == Landed ? kWrite : read_));
    }
    drawn_width_ = made ? drawn_width : 0;
    if (made) drawn_height_ = drawn_height, field_width_ = width, field_height_ = height;
    return made;
}

D3D12_GPU_DESCRIPTOR_HANDLE FrameWarp::Table(const std::array<Read, kReads>& reads, const Scratches* writes, const Read& target) {
    const auto step = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto cpu = tables_->GetCPUDescriptorHandleForHeapStart();
    auto gpu = tables_->GetGPUDescriptorHandleForHeapStart();
    cpu.ptr += SIZE_T{table_} * kTable * step;
    gpu.ptr += UINT64{table_} * kTable * step;
    table_ = (table_ + 1) % kTables;
    for (const auto& read : reads) {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = read.format;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(read.texture, &view, cpu);
        cpu.ptr += step;
    }
    for (const auto write : {Landed, Mark, Moved, Turn, Placed}) {  // u2 to u6
        D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format = write == Moved || write == Placed ? kField : kWord;
        view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        device_->CreateUnorderedAccessView(writes ? (*writes)[write].Get() : nullptr, nullptr, &view, cpu);
        cpu.ptr += step;
    }
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view{target.format, D3D12_UAV_DIMENSION_TEXTURE2D};  // u7: what a pixel shader has as its target
    device_->CreateUnorderedAccessView(target.texture, nullptr, &view, cpu);
    return gpu;
}

void FrameWarp::Run(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline, const Constants& constants, D3D12_GPU_DESCRIPTOR_HANDLE table,
                    UINT width, UINT height) {
    ID3D12DescriptorHeap* heaps[]{tables_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_.Get());
    list->SetPipelineState(pipeline);
    list->SetComputeRoot32BitConstants(0, sizeof constants / sizeof(float), &constants, 0);
    list->SetComputeRootDescriptorTable(1, table);
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
}

void FrameWarp::Draw(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pipeline, const Constants& constants,
                     D3D12_GPU_DESCRIPTOR_HANDLE table, D3D12_CPU_DESCRIPTOR_HANDLE target, UINT left, UINT width, UINT height) {
    ID3D12DescriptorHeap* heaps[]{tables_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetGraphicsRootSignature(root_.Get());
    list->SetPipelineState(pipeline);
    list->SetGraphicsRoot32BitConstants(0, sizeof constants / sizeof(float), &constants, 0);
    list->SetGraphicsRootDescriptorTable(1, table);
    const D3D12_VIEWPORT viewport{static_cast<float>(left), 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    const D3D12_RECT part{static_cast<LONG>(left), 0, static_cast<LONG>(left + width), static_cast<LONG>(height)};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &part);
    list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0);
}

bool FrameWarp::FitsPicture(ID3D12Resource* picture) const {
    if (!picture) return false;
    const auto desc = picture->GetDesc();
    return desc.Width == UINT64{width_} * 2 && desc.Height == height_ && Plain(desc.Format) == view_;
}

bool FrameWarp::RecordMotion(ID3D12GraphicsCommandList* list, const PairMotion& pair, const WarpEyes& eyes, ID3D12Resource* before,
                             ID3D12Resource* newest, std::string& error) {
    if (!pair.depth || !pair.motion || !pair.width || !pair.height || !Room(pair)) {
        Restart();
        error = "no room for the motion of a pair";
        return false;
    }
    newest_ ^= 1;
    auto& field = fields_[newest_];
    field.views = eyes;
    std::array<Read, kReads> reads{};
    reads[0] = {pair.motion.Get(), DXGI_FORMAT_R16G16_FLOAT};
    reads[1] = {pair.depth.Get(), DXGI_FORMAT_R32_FLOAT};
    const bool pictures = FitsPicture(before) && FitsPicture(newest) && before != newest;
    if (pictures) reads[2] = {newest, view_}, reads[3] = {before, view_};
    const auto table = beside_ ? D3D12_GPU_DESCRIPTOR_HANDLE{} : Table(reads, nullptr);
    D3D12_RESOURCE_BARRIER turn[]{Change(field.eyes[0].Get(), read_, target_), Change(field.eyes[1].Get(), read_, target_),
                                  Change(newest, D3D12_RESOURCE_STATE_COPY_DEST, read_), Change(before, D3D12_RESOURCE_STATE_COPY_DEST, read_)};
    const UINT turns = pictures ? 4 : 2;
    list->ResourceBarrier(turns, turn);
    for (UINT eye = 0; eye < 2; ++eye) {
        const auto& view = eyes[eye];
        // The right eye's record spans both halves, so a vector of it is half as long as the left's for the same motion.
        const Constants constants{view.drawn, view.drawn_before, view.to_before, {eye ? -1.f : -.5f, .5f},
                                  view.near_plane > 0 ? 1 / view.near_plane : 0, kMostMotion, {static_cast<float>(width_), static_cast<float>(height_)},
                                  {static_cast<float>(field_width_), static_cast<float>(field_height_)}, pictures ? 1.f : 0.f, static_cast<float>(eye),
                                  {static_cast<float>(drawn_width_), static_cast<float>(drawn_height_)}, view.camera,
                                  Packed(view.body, view.body.came, view.came), view.body.up};
        if (beside_) Run(list, motion_.Get(), constants, Table(reads, nullptr, {field.eyes[eye].Get(), kField}), field_width_, field_height_);
        else Draw(list, motion_.Get(), constants, table, Target(newest_ * 2 + eye), 0, field_width_, field_height_);
    }
    for (auto& barrier : turn) std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    list->ResourceBarrier(turns, turn);
    pairs_ = std::min(pairs_ + 1, 2u);
    followed_ = {};
    return true;
}

bool FrameWarp::RecordPicture(ID3D12GraphicsCommandList* list, ID3D12Resource* before, ID3D12Resource* newest, float part, std::string& error,
                              const Middles* detail, const Later& later) {
    if (!ready() || !FitsPicture(before) || !FitsPicture(newest) || before == newest || !(part > 0 && part <= kFurthest)) {
        error = "two pairs of one size are needed";
        return false;
    }
    if (clock_) list->EndQuery(clock_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, next_time_ * 2);
    D3D12_RESOURCE_BARRIER pictures[]{Change(newest, D3D12_RESOURCE_STATE_COPY_DEST, read_), Change(before, D3D12_RESOURCE_STATE_COPY_DEST, read_),
                                      Change(made_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, target_)};
    const bool follow = followed_ != std::array{before, newest};
    std::array<Constants, 2> constants;
    std::array<D3D12_GPU_DESCRIPTOR_HANDLE, 2> tables;
    std::vector<D3D12_RESOURCE_BARRIER> barriers(std::begin(pictures), std::end(pictures));
    for (UINT eye = 0; eye < 2; ++eye) {
        const auto& view = fields_[newest_].views[eye];
        const auto& own = scratch_[eye];
        const auto& turn = view.body.hands_turn[1];
        constants[eye] = {view.shown, view.shown_before, view.to_before, {turn[0], turn[1]}, turn[2], Ridden(view),
                          {static_cast<float>(width_), static_cast<float>(height_)},
                          {static_cast<float>(field_width_), static_cast<float>(field_height_)}, part, static_cast<float>(eye), {Fingers(view.body.fingers[0]), Fingers(view.body.fingers[1])},
                          HandsAnd(later.eyes[eye], view.body), Packed(view.body, later.neck[eye], view.came), view.body.up};
        // Only a camera translation makes a sideways road. A moving object and a pure
        // turn can give the same pixel speed. Recover the translation in the previous eye.
        const auto& span = view.drawn_before;
        const float across = view.near_plane * (view.camera[3] * (span[1] - span[0]) / static_cast<float>(drawn_width_) +
                                                view.camera[11] * span[0]);
        // The low two bits are the hands with cargo. This flag is for the picture pass alone.
        if ((!ride || *ride != 0) && std::abs(across) >= .05f && std::abs(across) < 5)
            constants[eye].body[3][3] += 4;
        tables[eye] = Table({{{newest, view_}, {fields_[newest_].eyes[eye].Get(), kField}, {}, {before, view_},
                              {fields_[newest_ ^ 1].eyes[eye].Get(), kField}, {own[Moved].Get(), kField}, {own[Turn].Get(), kWord},
                              {own[Placed].Get(), kField}, {own[Mark].Get(), kWord}}}, &own, {beside_ ? made_.Get() : nullptr, view_});
        for (const auto written : {Mark, Placed}) barriers.push_back(Change(own[written].Get(), read_, kWrite));
        if (follow) for (const auto written : {Turn, Moved}) barriers.push_back(Change(own[written].Get(), read_, kWrite));
    }
    ID3D12DescriptorHeap* heaps[]{tables_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_.Get());
    const auto run = [&](std::initializer_list<Pass> passes, std::initializer_list<Scratch> settle, std::initializer_list<Scratch> close = {}) {
        Send(list, barriers);
        for (const auto pass : passes) {
            list->SetPipelineState(passes_[pass].Get());
            for (UINT eye = 0; eye < 2; ++eye) {
                list->SetComputeRoot32BitConstants(0, sizeof(Constants) / sizeof(float), &constants[eye], 0);
                list->SetComputeRootDescriptorTable(1, tables[eye]);
                list->Dispatch((field_width_ + 7) / 8, (field_height_ + 7) / 8, 1);
            }
        }
        for (const auto& own : scratch_) {
            for (const auto written : settle) barriers.push_back(After(own[written].Get()));
            for (const auto written : close) barriers.push_back(Change(own[written].Get(), kWrite, read_));
        }
    };
    if (follow) {
        run({Clear}, {Mark, Turn, Landed});
        run({Curve, Marks}, {Mark, Turn});
        run({Flow}, {Mark}, {Turn, Moved});
        followed_ = {before, newest};
    }
    run({Splat, SplatBefore}, {Landed});
    run({Plan}, {Mark, Landed}, {Placed});
    const bool told = !beside_ && Quads();
    run({told ? LightTell : Light}, {Landed}, {Mark});
    Send(list, barriers);
    OwnSteps().Mark("where");
    for (UINT eye = 0; eye < 2; ++eye) {
        if (beside_) Run(list, blend_.Get(), constants[eye], tables[eye], width_, height_);
        else Draw(list, told ? blend_told_.Get() : blend_.Get(), constants[eye], tables[eye], Target(4), eye * width_, width_, height_);
        OwnSteps().Mark("blend");
        if (!detail) continue;
        auto taken = constants[eye];
        const auto& made = detail->made;
        std::copy(made.place[eye].begin(), made.place[eye].end(), taken.camera.begin());
        taken.camera[4] = static_cast<float>(made.width), taken.camera[5] = static_cast<float>(made.height);
        std::copy(detail->before.place[eye].begin(), detail->before.place[eye].end(), taken.camera.begin() + 8);
        const auto both = Table({{{detail->newest.eyes[eye], detail->newest.eyes[eye]->GetDesc().Format}, {}, {}, {detail->before.eyes[eye], detail->before.eyes[eye]->GetDesc().Format},
                                   {before, view_}, {newest, view_}, {}, {scratch_[eye][Placed].Get(), kField}, {scratch_[eye][Mark].Get(), kWord}}}, nullptr, {beside_ ? made.eyes[eye] : nullptr, DXGI_FORMAT_R16_FLOAT});
        // In COMMON either queue may read it without a word, and a compute list cannot name the pixel shader's state.
        auto turn = Change(made.eyes[eye], beside_ ? D3D12_RESOURCE_STATE_COMMON : kRead, target_);
        list->ResourceBarrier(1, &turn);
        if (beside_) {
            Run(list, detail_.Get(), taken, both, made.width, made.height);
        } else {
            device_->CreateRenderTargetView(made.eyes[eye], nullptr, Target(5 + eye));
            Draw(list, told ? detail_told_.Get() : detail_.Get(), taken, both, Target(5 + eye), 0, made.width, made.height);
        }
        std::swap(turn.Transition.StateBefore, turn.Transition.StateAfter);
        list->ResourceBarrier(1, &turn);
        OwnSteps().Mark("blend middle");
    }
    for (auto& barrier : pictures) std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    list->ResourceBarrier(3, pictures);
    if (clock_) {
        list->EndQuery(clock_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, next_time_ * 2 + 1);
        list->ResolveQueryData(clock_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, next_time_ * 2, 2, times_.Get(), UINT64{next_time_} * 2 * sizeof(UINT64));
    }
    return true;
}

UINT FrameWarp::MicrosecondsOf(UINT64 finished_list) const {
    UINT best = kTimes;
    for (UINT i = 0; i < kTimes; ++i) {
        if (timed_[i] && timed_[i] <= finished_list && (best == kTimes || timed_[i] > timed_[best])) best = i;
    }
    if (best == kTimes || !clock_ || !ticks_) return 0;
    const D3D12_RANGE range{best * 2 * sizeof(UINT64), (best * 2 + 2) * sizeof(UINT64)}, nothing{};
    void* data = nullptr;
    if (FAILED(times_->Map(0, &range, &data))) return 0;
    const auto* times = static_cast<const UINT64*>(data) + best * 2;
    const auto taken = times[1] > times[0] ? (times[1] - times[0]) * 1'000'000 / ticks_ : 0;
    times_->Unmap(0, &nothing);
    return static_cast<UINT>(std::min<UINT64>(taken, 1'000'000));
}

}  // namespace render
