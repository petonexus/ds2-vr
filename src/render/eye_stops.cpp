#include "render/eye_stops.h"

#include <combaseapi.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

#include "MiddleGroundCS.h"
#include "MiddlePlantsCS.h"
#include "MiddleTallCS.h"
#include "StopsGainCS.h"
#include "StopsGainThreeCS.h"
#include "StopsQuietCS.h"
#include "StopsShrinkCS.h"
#include "StopsShrinkThreeCS.h"
#include "render/middle_ways.h"

using Microsoft::WRL::ComPtr;

namespace render {
namespace {

constexpr auto kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto kWrite = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr float kEbb = .12f;  // as today's middles fade (dense_eyes.hlsl)

struct Setup {
    UINT dense[2], shown[2];
    std::array<float, 4> place;
    UINT left;
    float ebb;
    float less = 0, unused = 0;         // the two below: how much grass loses, and where the eye lies among the marks of it
    std::array<float, 4> plants{};
};
constexpr UINT kCell = 16, kMostCells = 256;  // of middle_tall.hlsl: pixels each way, and cells of one eye each way, for 4096 drawn pixels

// The passes and what they need, for one device. The game's picture holds them too, so that the card can end what it does when this version of
// the mod is gone.
struct Passes {
    enum Kind { Gain, Quiet, Shrink, GainThree, ShrinkThree, Plants, Ground, Tall, kKinds };
    static constexpr UINT kEach = 4, kTables = 12 * 24;  // up to twelve tables for a pair. The card is never this many pairs behind the game
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12RootSignature> root;
    std::array<ComPtr<ID3D12PipelineState>, kKinds> kinds;
    ComPtr<ID3D12DescriptorHeap> tables;
    ComPtr<ID3D12Resource> ground, tall;    // of middle_tall.hlsl, both eyes side by side: 1.1 MB, in UNORDERED_ACCESS, for whichever pair comes
    std::array<GUID, kKinds + 4> names{};  // of this version of the mod
    UINT next = 0;

    bool Make(ID3D12Resource* picture) {
        ComPtr<ID3D12Device> has;
        if (FAILED(picture->GetDevice(IID_PPV_ARGS(&has)))) return false;
        if (has == device) return Leave(picture);
        *this = {};
        const D3D12_DESCRIPTOR_RANGE ranges[]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0}, {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 2, 0, 0, 2}};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants = {0, 0, sizeof(Setup) / sizeof(UINT)};
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {2, ranges};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        const D3D12_ROOT_SIGNATURE_DESC desc{2, params, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> binary;
        if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &binary, nullptr)) ||
            FAILED(has->CreateRootSignature(0, binary->GetBufferPointer(), binary->GetBufferSize(), IID_PPV_ARGS(&root)))) return false;
        constexpr D3D12_SHADER_BYTECODE code[]{{StopsGainCS, sizeof StopsGainCS}, {StopsQuietCS, sizeof StopsQuietCS}, {StopsShrinkCS, sizeof StopsShrinkCS},
                                                {StopsGainThreeCS, sizeof StopsGainThreeCS}, {StopsShrinkThreeCS, sizeof StopsShrinkThreeCS},
                                                {MiddlePlantsCS, sizeof MiddlePlantsCS}, {MiddleGroundCS, sizeof MiddleGroundCS}, {MiddleTallCS, sizeof MiddleTallCS}};
        for (UINT i = 0; i < kKinds; ++i) {
            D3D12_COMPUTE_PIPELINE_STATE_DESC pass{};
            pass.pRootSignature = root.Get();
            pass.CS = code[i];
            if (FAILED(has->CreateComputePipelineState(&pass, IID_PPV_ARGS(&kinds[i])))) return false;
        }
        const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kTables * kEach, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        if (FAILED(has->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&tables)))) return false;
        const D3D12_HEAP_PROPERTIES of_card{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC cells{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, 2 * kMostCells, kMostCells, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                  D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
        if (FAILED(has->CreateCommittedResource(&of_card, D3D12_HEAP_FLAG_NONE, &cells, kWrite, nullptr, IID_PPV_ARGS(&ground)))) return false;
        cells.Format = DXGI_FORMAT_R8_UNORM;
        if (FAILED(has->CreateCommittedResource(&of_card, D3D12_HEAP_FLAG_NONE, &cells, kWrite, nullptr, IID_PPV_ARGS(&tall)))) return false;
        ground->SetName(L"ds2vr ground"), tall->SetName(L"ds2vr tall");
        for (auto& name : names)
            if (FAILED(CoCreateGuid(&name))) return false;
        if (!Leave(picture)) return false;
        device = std::move(has);
        return true;
    }

    // With this picture too: the game makes another one when its size changes.
    bool Leave(ID3D12Resource* picture) const {
        UINT size = 0;
        if (SUCCEEDED(picture->GetPrivateData(names.back(), &size, nullptr)) && size) return true;
        std::array<IUnknown*, kKinds + 4> held{root.Get(), tables.Get(), ground.Get(), tall.Get()};
        for (std::size_t i = 0; i < kKinds; ++i) held[4 + i] = kinds[i].Get();
        for (std::size_t i = 0; i < held.size(); ++i)
            if (FAILED(picture->SetPrivateDataInterface(names[i], held[i]))) return false;
        return true;
    }

    void Run(ID3D12GraphicsCommandList* list, Kind kind, const Setup& setup, std::array<ID3D12Resource*, 2> reads, std::array<ID3D12Resource*, 2> writes) {
        const auto step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        auto cpu = tables->GetCPUDescriptorHandleForHeapStart();
        auto gpu = tables->GetGPUDescriptorHandleForHeapStart();
        cpu.ptr += SIZE_T{next} * kEach * step;
        gpu.ptr += UINT64{next} * kEach * step;
        next = (next + 1) % kTables;
        for (auto* image : reads) {
            D3D12_SHADER_RESOURCE_VIEW_DESC view{};
            view.Format = image ? image->GetDesc().Format : DXGI_FORMAT_R16_FLOAT;
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            view.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(image, &view, cpu);
            cpu.ptr += step;
        }
        for (auto* image : writes) {
            D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
            view.Format = image ? image->GetDesc().Format : kStopsFormat;
            view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
            device->CreateUnorderedAccessView(image, nullptr, &view, cpu);
            cpu.ptr += step;
        }
        ID3D12DescriptorHeap* heaps[]{tables.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->SetComputeRootSignature(root.Get());
        list->SetPipelineState(kinds[kind].Get());
        list->SetComputeRoot32BitConstants(0, sizeof setup / sizeof(UINT), &setup, 0);
        list->SetComputeRootDescriptorTable(1, gpu);
        const UINT block = kind == Quiet ? 16 : kind == GainThree ? 12 : 8;
        const auto& size = kind == Shrink || kind == ShrinkThree ? setup.shown : setup.dense;  // of what it writes
        list->Dispatch((size[0] + block - 1) / block, (size[1] + block - 1) / block, 1);
    }
};
Passes g_passes;  // the game's render thread

// Three pixels for two of the picture, each way: there the passes that read less do.
bool Three(const Setup& setup) { return MiddleWays::Lean() && 2 * setup.dense[0] == 3 * setup.shown[0] && 2 * setup.dense[1] == 3 * setup.shown[1]; }

void Change(ID3D12GraphicsCommandList* list, ID3D12Resource* image, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    if (from == to) return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {image, 0, from, to};
    list->ResourceBarrier(1, &barrier);
}

D3D12_RESOURCE_BARRIER Written(ID3D12Resource* image) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = image;
    return barrier;
}

}  // namespace

bool StopsOf(ID3D12Device* device, UINT width, UINT height, ComPtr<ID3D12Resource>& to, std::vector<ComPtr<ID3D12Resource>>& replaced) {
    if (to) {
        const auto had = to->GetDesc();
        if (had.Width == width && had.Height == height) return true;
        replaced.push_back(std::move(to));
    }
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, width, height, 1, 1, kStopsFormat, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                   D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&to)))) return false;
    to->SetName(L"ds2vr stops");
    return true;
}

bool PutSmaller(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, D3D12_RESOURCE_STATES state, const MiddleOutput& eye, std::string& why) {
    const auto refuse = [&](const char* reason) { why = reason; return false; };
    const auto size = eye.dense ? eye.dense->GetDesc() : D3D12_RESOURCE_DESC{};
    const auto to = picture->GetDesc();
    if (!eye.dense || !eye.shown_width || !eye.shown_height || eye.shown_left + eye.shown_width > to.Width || eye.shown_height > to.Height ||
        size.Width < eye.shown_width || size.Width > 2 * eye.shown_width || size.Height < eye.shown_height || size.Height > 2 * eye.shown_height ||
        eye.drawn.width != eye.eye.width || eye.drawn.height != eye.eye.height) return refuse("no larger eye that covers all of it");
    if (!g_passes.Make(picture)) {
        g_passes = {};
        return refuse("the graphics card refused the passes for the larger eyes");
    }
    const Setup setup{{static_cast<UINT>(size.Width), size.Height}, {eye.shown_width, eye.shown_height}, {}, eye.shown_left, 0};
    Change(list, eye.dense, kWrite, kRead);
    Change(list, picture, state, kWrite);
    g_passes.Run(list, Three(setup) ? Passes::ShrinkThree : Passes::Shrink, setup, {eye.dense, nullptr}, {picture, nullptr});
    Change(list, picture, kWrite, state);
    if (state == kWrite) {  // DLSS may write there next
        const auto written = Written(picture);
        list->ResourceBarrier(1, &written);
    }
    Change(list, eye.dense, kRead, kWrite);
    return true;
}

bool PutPlain(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, D3D12_RESOURCE_STATES state, ID3D12Resource* drawn,
              D3D12_RESOURCE_STATES drawn_state, UINT width, UINT height, UINT shown_width, UINT shown_height, std::string& why) {
    const auto from = drawn->GetDesc(), to = picture->GetDesc();
    if (drawn == picture || !shown_width || !shown_height || shown_width > to.Width || shown_height > to.Height || !width || !height || width > from.Width ||
        height > from.Height || width > 2 * shown_width || height > 2 * shown_height || !g_passes.Make(picture)) {
        why = "the drawn eye cannot be shown as it is";
        return false;
    }
    const Setup setup{{width, height}, {shown_width, shown_height}, {1 / static_cast<float>(from.Width), 1 / static_cast<float>(from.Height)}, 0, 0};
    const auto readable = drawn_state & kRead ? drawn_state : kRead;
    Change(list, drawn, drawn_state, readable);
    Change(list, picture, state, kWrite);
    g_passes.Run(list, Passes::Shrink, setup, {drawn, nullptr}, {picture, nullptr});
    Change(list, picture, kWrite, state);
    Change(list, drawn, readable, drawn_state);
    return true;
}

bool KeepStops(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, D3D12_RESOURCE_STATES state, const std::array<MiddleOutput, 2>& eyes,
               PairMiddle& kept, std::vector<ComPtr<ID3D12Resource>>& replaced, std::string& why, bool more) {
    const bool goes_on = more && kept.width && (kept.has[0] || kept.has[1]);
    const UINT had_width = kept.width, had_height = kept.height;
    if (!goes_on) kept.has = {};
    kept.width = 0;
    const auto refuse = [&](const char* reason) { why = reason, kept.has = {}; return false; };
    const auto size = eyes[0].dense ? eyes[0].dense->GetDesc() : eyes[1].dense ? eyes[1].dense->GetDesc() : D3D12_RESOURCE_DESC{};
    const auto width = static_cast<UINT>(size.Width), height = size.Height;
    std::array<Setup, 2> setups{};
    std::array<bool, 2> three{};
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& at = eyes[i];
        if (!at.dense) continue;
        const auto is = at.dense->GetDesc();
        if (is.Width != width || is.Height != height || !at.eye.width || !at.eye.height || !at.drawn.width || !at.drawn.height ||
            at.drawn.left < at.eye.left || at.drawn.top < at.eye.top) return refuse("no larger eye of this pair");
        const float across = static_cast<float>(at.shown_width) / static_cast<float>(at.eye.width),
                    down = static_cast<float>(at.shown_height) / static_cast<float>(at.eye.height);
        const std::array place{static_cast<float>(at.drawn.left - at.eye.left) * across, static_cast<float>(at.drawn.top - at.eye.top) * down,
                               static_cast<float>(at.drawn.width) * across, static_cast<float>(at.drawn.height) * down};
        const bool whole = at.drawn.width == at.eye.width && at.drawn.height == at.eye.height;
        kept.ebb = whole || at.to_edge ? 0 : kEbb;
        setups[i] = {{width, height}, {at.shown_width, at.shown_height}, place, at.shown_left, kept.ebb};
        three[i] = whole && Three(setups[i]);
        kept.place[i] = {place[0] / static_cast<float>(at.shown_width), place[1] / static_cast<float>(at.shown_height),
                         place[2] / static_cast<float>(at.shown_width), place[3] / static_cast<float>(at.shown_height)};
    }
    if (!width || (goes_on && (had_width != width || had_height != height))) return refuse("no larger eye of this pair");
    if (!g_passes.Make(picture)) {
        g_passes = {};
        return refuse("the graphics card refused the passes for the larger eyes");
    }
    auto* const rough = RoughStops(picture, width, height, why);
    if (!rough) return false;
    // The eyes come in turn, and the places that hold them too: one texture is enough for whichever it is.
    if (const std::size_t only = eyes[0].dense ? 0 : 1; !goes_on && !eyes[1 - only].dense && !kept.stops[only]) std::swap(kept.stops[0], kept.stops[1]);
    for (std::size_t i = 0; i < 2; ++i)
        if (eyes[i].dense && !StopsOf(g_passes.device.Get(), width, height, kept.stops[i], replaced)) return refuse("no room for what the larger eyes add");

    Change(list, picture, state, kRead);
    for (std::size_t i = 0; i < 2; ++i) {
        if (!eyes[i].dense) continue;
        Change(list, eyes[i].dense, kWrite, kRead);
        g_passes.Run(list, three[i] ? Passes::GainThree : Passes::Gain, setups[i], {eyes[i].dense, picture}, {rough, nullptr});
        Change(list, eyes[i].dense, kRead, kWrite);
        Change(list, rough, kWrite, kRead);
        if (kept.plants) setups[i].less = kept.less[i], setups[i].plants = kept.plants_at[i];
        auto* const plants = setups[i].less > 0 ? kept.plants.Get() : nullptr;
        if (plants) Change(list, plants, kWrite, kRead);
        g_passes.Run(list, Passes::Quiet, setups[i], {rough, plants}, {nullptr, kept.stops[i].Get()});
        if (plants) Change(list, plants, kRead, kWrite);
        Change(list, rough, kRead, kWrite);
        kept.has[i] = true;
    }
    Change(list, picture, kRead, state);
    kept.width = width, kept.height = height;
    return true;
}

void MarkPlants(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, const PairMotion& motion, const std::array<Stand, 2>& stands, const std::array<MiddleOutput, 2>& eyes,
                PairMiddle& kept, std::vector<ComPtr<ID3D12Resource>>& replaced) {
    std::array<float, 2> less{}, apart{};
    UINT width = 0, height = 0;
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& at = eyes[i];
        if (!at.dense) continue;
        kept.less[i] = 0;
        // Of the tiles that were kept, and four pixels at least: the pass reads them by fours.
        if (at.eye.left + at.eye.width > 2 * motion.width || at.eye.top + at.eye.height > motion.height || at.eye.width < 4 || at.eye.height < 4 || !at.drawn.width || !at.drawn.height) continue;
        less[i] = std::clamp(MiddleWays::Of(MiddleWays::plants, static_cast<unsigned>(i)), 0.f, 1.f);
        if (less[i] > 0) width = std::max(width, (at.drawn.width + 1) / 2), height = std::max(height, (at.drawn.height + 1) / 2);
    }
    if (!width || !motion.depth || !g_passes.Make(picture)) return;
    if (const auto had = kept.plants ? kept.plants->GetDesc() : D3D12_RESOURCE_DESC{}; had.Width != 2 * width || had.Height != height) {
        if (kept.plants) replaced.push_back(std::move(kept.plants));
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, 2 * width, height, 1, 1, DXGI_FORMAT_R8_UNORM, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                       D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
        if (FAILED(g_passes.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&kept.plants)))) return;
        kept.plants->SetName(L"ds2vr plants");
    }
    Change(list, motion.depth.Get(), kWrite, kRead);
    // What stands high over the ground is no grass.
    struct Cells { UINT cells[2], left; float near_plane; UINT room[4]; std::array<float, 4> lens; std::array<float, 3> rise; float feet; };
    static_assert(sizeof(Cells) == sizeof(Setup));
    std::array<Cells, 2> cells{};
    for (std::size_t i = 0; i < 2; ++i) {
        if (!(less[i] > 0)) continue;
        const auto& eye = eyes[i].eye;
        const auto& stand = stands[eye.left > 0];  // one eye alone is in the left tile, whichever it is
        cells[i] = {{(eye.width + kCell - 1) / kCell, (eye.height + kCell - 1) / kCell}, static_cast<UINT>(i) * kMostCells, stand.near_plane,
                    {eye.left, eye.top, eye.left + eye.width, eye.top + eye.height}, stand.lens, stand.rise, stand.feet};
        const bool known = stand.near_plane > 0 && (stand.rise[0] != 0 || stand.rise[1] != 0 || stand.rise[2] != 0);
        if (known && cells[i].cells[0] <= kMostCells && cells[i].cells[1] <= kMostCells) apart[i] = 1 - std::clamp(MiddleWays::Of(MiddleWays::trees, static_cast<unsigned>(i)), 0.f, 1.f);
        if (apart[i] > 0) g_passes.Run(list, Passes::Ground, std::bit_cast<Setup>(cells[i]), {motion.depth.Get(), nullptr}, {g_passes.ground.Get(), nullptr});
    }
    const bool any = apart[0] > 0 || apart[1] > 0;
    if (any) Change(list, g_passes.ground.Get(), kWrite, kRead);
    for (std::size_t i = 0; i < 2; ++i)
        if (apart[i] > 0) g_passes.Run(list, Passes::Tall, std::bit_cast<Setup>(cells[i]), {g_passes.ground.Get(), nullptr}, {g_passes.tall.Get(), nullptr});
    if (any) Change(list, g_passes.ground.Get(), kRead, kWrite), Change(list, g_passes.tall.Get(), kWrite, kRead);
    for (std::size_t i = 0; i < 2; ++i) {
        if (!(less[i] > 0)) continue;
        const auto& at = eyes[i];
        struct Marks { UINT marks[2], start[2], room[4], left, tall_left, cells[2]; float apart, unused[3]; };
        const auto from = static_cast<UINT>(i) * width;
        const Marks marks{{width, height}, {at.drawn.left, at.drawn.top}, {at.eye.left, at.eye.top, at.eye.left + at.eye.width, at.eye.top + at.eye.height}, from,
                          cells[i].left, {cells[i].cells[0], cells[i].cells[1]}, apart[i], {}};
        static_assert(sizeof marks == sizeof(Setup));
        g_passes.Run(list, Passes::Plants, std::bit_cast<Setup>(marks), {motion.depth.Get(), apart[i] > 0 ? g_passes.tall.Get() : nullptr}, {kept.plants.Get(), nullptr});
        kept.less[i] = less[i];
        const auto across = static_cast<float>(2 * width), down = static_cast<float>(height);
        kept.plants_at[i] = {static_cast<float>(from) / across, 0, static_cast<float>(at.drawn.width) / 2 / across, static_cast<float>(at.drawn.height) / 2 / down};
    }
    if (any) Change(list, g_passes.tall.Get(), kRead, kWrite);
    Change(list, motion.depth.Get(), kRead, kWrite);
}

void ForgetStops() { g_passes = {}; }

}  // namespace render
