#include "render/eye_build.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "BuildStepCS.h"
#include "BuildWipeCS.h"
#include "BuildBackACS.h"
#include "BuildBackBCS.h"
#include "BuildFollowCS.h"
#include "BuildNearACS.h"
#include "BuildNearBCS.h"
#include "BuildSpreadCS.h"
#include "BuildSplatACS.h"
#include "BuildSplatBCS.h"
#include "BuildCracksCS.h"
#include "BuildFoldCS.h"
#include "BuildHolesCS.h"
#include "BuildComposeCS.h"
#include "BuildSidesCS.h"
#include "BuildPaintCS.h"
#include "BuildLeadCS.h"
#include "BuildLendCS.h"

namespace render {
namespace {

constexpr auto kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto kWrite = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr UINT kAllTiles = 32768;
constexpr std::uint32_t kOldest = 8;  // frames
constexpr double kFarthest = 5;       // metres: another place, not a step

struct Kind {
    DXGI_FORMAT store, view;  // of the kept pictures, and how they are read and written
};
Kind KindOf(DXGI_FORMAT picture) {
    switch (picture) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return {DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM};
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: case DXGI_FORMAT_R10G10B10A2_UNORM:
        return {DXGI_FORMAT_R10G10B10A2_TYPELESS, DXGI_FORMAT_R10G10B10A2_UNORM};
    default: return {DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN};
    }
}

D3D12_RESOURCE_BARRIER Change(ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to, UINT part = 0) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, part, from, to};
    return barrier;
}

D3D12_TEXTURE_COPY_LOCATION Part(ID3D12Resource* texture, UINT part = 0) {
    D3D12_TEXTURE_COPY_LOCATION at{texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
    at.SubresourceIndex = part;
    return at;
}

double Distance(const BuildEye& a, const BuildEye& b) {
    double sum = 0;
    for (std::size_t i = 0; i < 3; ++i) sum += (a.position[i] - b.position[i]) * (a.position[i] - b.position[i]);
    return std::sqrt(sum);
}

// Where a point's place in the picture of `now` was in that of `before`, by the camera alone: WarpEye::camera.
std::array<float, 12> Camera(const BuildEye& now, const std::array<float, 4>& spans, const BuildEye& before, double width, double height) {
    const auto& was = before.shown;
    const auto dot = [](const std::array<double, 3>& a, const std::array<double, 3>& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    // What a texel to the right, a texel down, the corner of the picture and one of depth add to the way from the older eye, in the world.
    std::array<std::array<double, 3>, 4> add{};
    for (std::size_t i = 0; i < 3; ++i) {
        add[0][i] = now.right[i] * (spans[1] - spans[0]) / width;
        add[1][i] = now.up[i] * (spans[2] - spans[3]) / height;
        add[2][i] = now.right[i] * spans[0] + now.up[i] * spans[3] + now.forward[i];
        add[3][i] = (now.position[i] - before.position[i]) / now.near_plane;
    }
    std::array<float, 12> rows{};
    for (std::size_t i = 0; i < 4; ++i) {
        const double x = dot(add[i], before.right), y = dot(add[i], before.up), ahead = dot(add[i], before.forward);
        rows[i] = static_cast<float>((x - was[0] * ahead) * width / (was[1] - was[0]));
        rows[4 + i] = static_cast<float>((was[3] * ahead - y) * height / (was[3] - was[2]));
        rows[8 + i] = static_cast<float>(ahead);
    }
    return rows;
}

}  // namespace

std::unique_ptr<EyeBuild> EyeBuild::Create(ID3D12Device* device, ID3D12CommandQueue* queue, DXGI_FORMAT picture, UINT width, UINT height,
                                           std::string& error) {
    std::unique_ptr<EyeBuild> build(new EyeBuild);
    auto& b = *build;
    const auto kind = KindOf(picture);
    b.device_ = device;
    b.format_ = picture;
    b.view_ = kind.view;
    b.W_ = width / 2, b.H_ = height, b.w_ = b.W_ / 2, b.h_ = b.H_ / 2;
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support{kind.view};
    const bool fits = kind.view != DXGI_FORMAT_UNKNOWN && width >= 256 && width % 4 == 0 && height >= 128 && height % 2 == 0;
    if (!fits || FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof support)) ||
        !(support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD) || !(support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE)) {
        error = "no eye can be made in pictures of this kind (" + std::to_string(static_cast<int>(picture)) + ")";
        return nullptr;
    }

    const D3D12_DESCRIPTOR_RANGE ranges[]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 5, 0, 0, 0}, {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 4, kBuffers, 0, 5}};
    std::array<D3D12_ROOT_PARAMETER, 3 + kBuffers> params{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants = {0, 0, sizeof(One) / sizeof(UINT)};
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[1].Descriptor.ShaderRegister = 1;
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[2].DescriptorTable = {2, ranges};
    for (UINT i = 0; i < kBuffers; ++i) {
        params[3 + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        params[3 + i].Descriptor.ShaderRegister = i;
    }
    D3D12_STATIC_SAMPLER_DESC smooth{};
    smooth.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    smooth.AddressU = smooth.AddressV = smooth.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    smooth.MaxAnisotropy = 1;
    smooth.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    smooth.MaxLOD = D3D12_FLOAT32_MAX;
    const D3D12_ROOT_SIGNATURE_DESC desc{static_cast<UINT>(params.size()), params.data(), 1, &smooth, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    Com<ID3DBlob> binary;
    bool made = SUCCEEDED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &binary, nullptr)) &&
                SUCCEEDED(device->CreateRootSignature(0, binary->GetBufferPointer(), binary->GetBufferSize(), IID_PPV_ARGS(&b.root_)));
    const D3D12_SHADER_BYTECODE code[kPasses]{{BuildStepCS, sizeof BuildStepCS}, {BuildWipeCS, sizeof BuildWipeCS}, {BuildBackACS, sizeof BuildBackACS},
        {BuildBackBCS, sizeof BuildBackBCS}, {BuildFollowCS, sizeof BuildFollowCS}, {BuildNearACS, sizeof BuildNearACS}, {BuildNearBCS, sizeof BuildNearBCS},
        {BuildSpreadCS, sizeof BuildSpreadCS}, {BuildSplatACS, sizeof BuildSplatACS}, {BuildSplatBCS, sizeof BuildSplatBCS}, {BuildCracksCS, sizeof BuildCracksCS},
        {BuildFoldCS, sizeof BuildFoldCS}, {BuildHolesCS, sizeof BuildHolesCS}, {BuildComposeCS, sizeof BuildComposeCS}, {BuildSidesCS, sizeof BuildSidesCS},
        {BuildPaintCS, sizeof BuildPaintCS}, {BuildLeadCS, sizeof BuildLeadCS}, {BuildLendCS, sizeof BuildLendCS}};
    for (int i = 0; i < kPasses; ++i) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC pass{};
        pass.pRootSignature = b.root_.Get();
        pass.CS = code[i];
        made = made && SUCCEEDED(device->CreateComputePipelineState(&pass, IID_PPV_ARGS(&b.passes_[i])));
    }

    const auto place = [&](UINT64 bytes, D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state, Com<ID3D12Resource>& to) {
        const D3D12_HEAP_PROPERTIES heap{type};
        const D3D12_RESOURCE_DESC buffer{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, flags};
        made = made && SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, state, nullptr, IID_PPV_ARGS(&to)));
    };
    const UINT64 P = UINT64{b.w_} * b.h_, full = UINT64{b.W_} * b.H_;
    std::array<UINT64, kBuffers> sizes{};
    sizes[Steps] = P * 12 * kPlaces, sizes[Near] = P * 4 * kPlaces;
    sizes[Way2] = P * 8;
    sizes[MapK] = sizes[MendK] = P * 4 * kSources, sizes[MapP] = sizes[MendP] = P * 8 * kSources;
    sizes[Tiles] = kAllTiles * 4, sizes[Deep] = sizes[Side] = full * 4;
    for (UINT i = 0; i < kBuffers; ++i) {
        if (!sizes[i]) continue;
        place(sizes[i], D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON, b.buffers_[i]);
    }
    // The UAV barrier after Spread ends the last read of the four temporary arrays. SplatA and the passes
    // after it can then write the same storage. Wipe already uses MapK and Side, so those must stay separate.
    b.buffers_[BackK] = b.buffers_[MendK], b.buffers_[BackI] = b.buffers_[Deep];
    b.buffers_[Way] = b.buffers_[MapP], b.buffers_[Turn] = b.buffers_[MendP];
    constexpr UINT64 kStep = (sizeof(Numbers) + 255) & ~UINT64{255};
    place(kStep * kInFlight * kSets, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ, b.numbers_);
    place(sizeof(UINT64) * 2 * kInFlight, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST, b.times_);
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC texture{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, b.W_, b.H_, kPlaces, 1, kind.store, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_NONE};
    made = made && SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture, kRead, nullptr, IID_PPV_ARGS(&b.pictures_)));
    texture.DepthOrArraySize = 1;
    texture.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    made = made && SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture, kWrite, nullptr, IID_PPV_ARGS(&b.made_)));
    const D3D12_DESCRIPTOR_HEAP_DESC tables{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kInFlight * kViews, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    made = made && SUCCEEDED(device->CreateDescriptorHeap(&tables, IID_PPV_ARGS(&b.tables_)));
    void *up = nullptr, *back = nullptr;
    const D3D12_RANGE none{};
    if (!made || FAILED(b.numbers_->Map(0, &none, &up)) || FAILED(b.times_->Map(0, nullptr, &back))) {
        error = "no room on the card to make an eye";
        return nullptr;
    }
    b.written_ = static_cast<std::uint8_t*>(up);
    b.read_ = static_cast<const UINT64*>(back);
    const D3D12_QUERY_HEAP_DESC clock{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2 * kInFlight};
    if (FAILED(device->CreateQueryHeap(&clock, IID_PPV_ARGS(&b.clock_))) || FAILED(queue->GetTimestampFrequency(&b.ticks_))) b.clock_.Reset();
    return build;
}

// Pairs with one eye are drawn larger than those with both, in turns: the first change makes room for the whole size, and no later one makes any.
bool EyeBuild::Room(PairMotion& motion, UINT width, UINT height) {
    const bool grows = motion.depth && motion.motion;
    const auto had = grows ? motion.depth->GetDesc() : D3D12_RESOURCE_DESC{};
    if (!grows || had.Width < UINT64{width} * 2 || had.Height < height) {
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, UINT64{grows ? std::max(width, W_) : width} * 2, grows ? std::max(height, H_) : height, 1, 1,
                                 DXGI_FORMAT_R32_FLOAT, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN,
                                 D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
        motion = {};
        const auto make = [&](Com<ID3D12Resource>& to) {
            return SUCCEEDED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&to)));
        };
        if (!make(motion.depth)) return false;
        desc.Format = DXGI_FORMAT_R16G16_FLOAT;
        if (!make(motion.motion)) return false;
    }
    motion.width = width, motion.height = height;
    return true;
}

void EyeBuild::Restart() {
    places_ = {};
    last_.reset();
}

// The oldest place takes the newest picture.
UINT EyeBuild::Keep(const BuildFrame& frame, unsigned side) {
    const auto oldest = std::ranges::min_element(places_, {}, &Kept::order);
    *oldest = {frame.eyes[side], frame.seconds, frame.serial, ++order_, side, frame.leads[side].has_value(), frame.limbs};
    return static_cast<UINT>(oldest - places_.begin());
}

bool EyeBuild::Record(ID3D12GraphicsCommandList* list, ID3D12Resource* game, const PairMotion& kept, const BuildFrame& frame, ID3D12Resource* picture,
                      Made& made, std::string& error, const Lending* lending) {
    const bool single = frame.drawn[0] != frame.drawn[1];
    made.given = !single && frame.paired;
    made.lent = false;
    // An eye drawn alone may be wider than its picture (ds2/one_eye.h, own.across). What is made after it needs no finer depth than that has.
    const UINT lead_width = std::min(kept.width, W_), lead_height = std::min(kept.height, H_);
    made.motion_failed = false;
    if (!list || !game || !picture || !kept.depth || !kept.motion || !kept.width || !kept.height || !(frame.drawn[0] || frame.drawn[1])) {
        error = "the frame came without its depth";
        return false;
    }
    if (last_ && (frame.serial <= last_->serial || Distance(frame.eyes[0], last_->eyes[0]) > kFarthest)) Restart();
    const unsigned drawn = frame.drawn[0] ? 0 : 1, other = 1 - drawn;
    std::array<UINT, 2> now{};
    for (unsigned side = 0; side < 2; ++side) if (frame.drawn[side]) now[side] = Keep(frame, side);

    // The eye drawn now, the last picture of the other one, then whatever is newest.
    std::array<UINT, kSources> from{now[drawn]};
    UINT count = 1;
    if (single) {
        const auto usable = [&](const Kept& at) { return at.order && frame.serial - at.serial <= kOldest && Distance(at.eye, frame.eyes[drawn]) < kFarthest; };
        std::array<UINT, kPlaces> old{};
        UINT olds = 0;
        for (UINT i = 0; i < kPlaces; ++i) if (i != now[drawn] && usable(places_[i])) old[olds++] = i;
        std::sort(old.begin(), old.begin() + olds, [&](UINT a, UINT b) { return places_[a].order > places_[b].order; });
        const auto own = std::find_if(old.begin(), old.begin() + olds, [&](UINT i) { return places_[i].side == other; });
        if (own == old.begin() + olds) {
            error = "the eye that is made was never drawn";
            Restart();
            return false;
        }
        from[count++] = *own;
        for (UINT i = 0; i < olds && count < kSources; ++i) if (old[i] != *own) from[count++] = old[i];
    }

    // Only allocate motion for a usable frame. Keep has reserved slots whose contents
    // have yet to reach the card, so discard the reservations on a real refusal.
    if (!made.given && !Room(made.motion, lead_width, lead_height)) {
        Restart();
        made.motion_failed = true;
        error = "the card refused motion textures for the reconstructed eye";
        return false;
    }

    const auto frame_turn = turn_ = (turn_ + 1) % kInFlight;
    const auto& origin = frame.eyes[drawn].position;
    const auto cam = [&](const BuildEye& eye, double seconds, bool moves, UINT place) {
        Cam out{eye.drawn, eye.shown, {}, {}, {}, {}, {moves ? 0.f : 1.f, static_cast<float>(place), eye.near_plane, 0}};
        for (std::size_t i = 0; i < 3; ++i)
            (i == 0 ? out.a : i == 1 ? out.b : out.c) = {static_cast<float>(eye.right[i]), static_cast<float>(eye.up[i]), static_cast<float>(-eye.forward[i]), 0},
            out.p[i] = static_cast<float>(eye.position[i] - origin[i]);
        out.p[3] = static_cast<float>(seconds - frame.seconds);
        return out;
    };
    const UINT P = w_ * h_;
    const bool follows = last_ && last_->serial + 1 == frame.serial;
    const auto& was = follows ? *last_ : frame;
    constexpr UINT64 kStep = (sizeof(Numbers) + 255) & ~UINT64{255};
    const auto numbers_at = [&](unsigned set) { return (UINT64{frame_turn} * kSets + set) * kStep; };
    // One set of numbers for each eye that was drawn, and the made one goes with the only one of those.
    for (unsigned set = 0; set < (single ? 1u : 2u); ++set) {
        const unsigned side = single ? drawn : set;
        Numbers all{w_, h_, W_, H_, count, side, P * kPlaces - 1, P - 1, P * kSources - 1, kept.width, kept.height, !single && side ? kept.width : 0,
                    lead_width, lead_height, keeps_edges_ ? 1u : 0u, (clears_sky_ ? 1u : 0u) | (fills_own_ ? 2u : 0u), {}, {}, {}, {}, {}};
        all.to = cam(frame.eyes[other], frame.seconds, true, 0);
        all.to.more[3] = prefers_own_ ? 1.f : 0.f;
        for (UINT i = 0; i < count; ++i) {
            const auto& at = places_[i ? from[i] : now[side]];
            all.src[i] = cam(at.eye, at.seconds, at.moves, i ? from[i] : now[side]);
            all.src[i].more[3] = at.side == other ? 1.f : 0.f;
        }
        const auto& lead = frame.leads[side];
        all.old = lead ? cam(lead->eye, frame.seconds - lead->seconds, true, 0) : all.src[0];
        for (unsigned eye = 0; eye < 2; ++eye) all.was[eye] = cam(was.eyes[eye], follows ? was.seconds : frame.seconds - 1, true, 0);
        for (unsigned arm = 0; single && arm < 2; ++arm) {
            const auto &then = places_[from[1]].limbs[arm], &here = frame.limbs[arm];
            const auto went = then && here ? core::Between(*then, *here, origin) : std::nullopt;
            if (!went) continue;
            auto& out = all.limbs[arm];
            for (std::size_t i = 0; i < out.joints.size(); ++i) out.joints[i] = {went->joints[i].x, went->joints[i].y, went->joints[i].z, 1};
            for (std::size_t i = 0; i < out.turns.size(); ++i) {
                const auto& [turn, pivot, way] = went->moves[i];
                out.turns[i] = {turn.x, turn.y, turn.z, turn.w}, out.ways[i] = {way.x, way.y, way.z, 0};
            }
        }
        std::memcpy(written_ + numbers_at(set), &all, sizeof all);
    }

    const auto size = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto view = tables_->GetCPUDescriptorHandleForHeapStart();
    view.ptr += SIZE_T{size} * frame_turn * kViews;
    const auto next = [&] { const auto at = view; view.ptr += size; return at; };
    D3D12_SHADER_RESOURCE_VIEW_DESC read{DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, {}};
    read.Texture2D.MipLevels = 1;
    device_->CreateShaderResourceView(kept.depth.Get(), &read, next());
    read.Format = DXGI_FORMAT_R16G16_FLOAT;
    device_->CreateShaderResourceView(kept.motion.Get(), &read, next());
    read = {view_, D3D12_SRV_DIMENSION_TEXTURE2DARRAY, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, {}};
    read.Texture2DArray = {0, 1, 0, kPlaces, 0, 0};
    device_->CreateShaderResourceView(pictures_.Get(), &read, next());
    // The made eye's own last picture is source 1. What is kept of another one tells nothing of it.
    const auto has = [&](const PairMiddle* middle, unsigned side) {
        return middle && middle->width && middle->has[side] && middle->stops[side] && middle->width == lending->now->width && middle->height == lending->now->height;
    };
    const bool lends = single && lending && lending->to && has(lending->now, drawn) && frame.parts[other][2] > 0;
    const bool lent_then = lends && has(lending->then, other) && places_[from[1]].serial == lending->then_serial;
    read = {DXGI_FORMAT_R8_SNORM, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, {}};
    read.Texture2D.MipLevels = 1;
    device_->CreateShaderResourceView(lends ? lending->now->stops[drawn].Get() : nullptr, &read, next());
    device_->CreateShaderResourceView(lent_then ? lending->then->stops[other].Get() : nullptr, &read, next());
    D3D12_UNORDERED_ACCESS_VIEW_DESC write{view_, D3D12_UAV_DIMENSION_TEXTURE2D, {}};
    device_->CreateUnorderedAccessView(made_.Get(), nullptr, &write, next());
    write.Format = DXGI_FORMAT_R32_FLOAT;  // said, because a pair that is given has neither of these two
    device_->CreateUnorderedAccessView(made.motion.depth.Get(), nullptr, &write, next());
    write.Format = DXGI_FORMAT_R16G16_FLOAT;
    device_->CreateUnorderedAccessView(made.motion.motion.Get(), nullptr, &write, next());
    write.Format = DXGI_FORMAT_R8_SNORM;
    device_->CreateUnorderedAccessView(lends ? lending->to : nullptr, nullptr, &write, next());

    if (clock_) list->EndQuery(clock_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, frame_turn * 2);
    // Each drawn eye goes to the history and to its own half of the pair.
    for (unsigned side = 0; side < 2; ++side) {
        if (!frame.drawn[side]) continue;
        const UINT left = !single && side ? W_ : 0;
        const D3D12_BOX box{left, 0, 0, left + W_, H_, 1};
        const auto source = Part(game), history = Part(pictures_.Get(), now[side]), pair = Part(picture);
        auto turn = Change(pictures_.Get(), kRead, D3D12_RESOURCE_STATE_COPY_DEST, now[side]);
        list->ResourceBarrier(1, &turn);
        list->CopyTextureRegion(&history, 0, 0, 0, &source, &box);
        std::swap(turn.Transition.StateBefore, turn.Transition.StateAfter);
        list->ResourceBarrier(1, &turn);
        list->CopyTextureRegion(&pair, side * W_, 0, 0, &source, &box);
    }

    ID3D12DescriptorHeap* heaps[]{tables_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_.Get());
    auto table = tables_->GetGPUDescriptorHandleForHeapStart();
    table.ptr += UINT64{size} * frame_turn * kViews;
    list->SetComputeRootDescriptorTable(2, table);
    for (UINT i = 0; i < kBuffers; ++i) list->SetComputeRootUnorderedAccessView(3 + i, buffers_[i]->GetGPUVirtualAddress());
    const auto use = [&](unsigned set) { list->SetComputeRootConstantBufferView(1, numbers_->GetGPUVirtualAddress() + numbers_at(set)); };
    const auto run = [&](Pass pass, UINT source, UINT width, UINT height) {
        list->SetPipelineState(passes_[pass].Get());
        list->SetComputeRoot32BitConstant(0, source, 0);
        list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    };
    const auto wall = [&] {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        list->ResourceBarrier(1, &barrier);
    };
    const auto each = [&](Pass pass, UINT first, UINT end) {
        for (UINT source = first; source < end; ++source) run(pass, source, w_, h_);
        wall();
    };
    for (unsigned set = 0; set < (single ? 1u : 2u); ++set) use(set), run(Step, 0, w_, h_);
    if (single) {
        for (UINT source = 0; source < count; ++source) {
            list->SetPipelineState(passes_[Wipe].Get());
            list->SetComputeRoot32BitConstant(0, source, 0);
            list->Dispatch((P + 63) / 64, 1, 1);
        }
        wall();
        for (const auto pass : {BackA, BackB, Follow, NearA, NearB, Spread}) each(pass, 1, 2);
        for (const auto pass : {SplatA, SplatB, Cracks, Fold}) each(pass, 0, 2);
        if (count > 2) {
            each(Holes, 0, 1);
            for (const auto pass : {SplatA, SplatB, Cracks}) each(pass, 2, count);
        }
        for (const auto pass : {Compose, Sides, Paint}) run(pass, 0, W_, H_), wall();
        run(Lead, 0, lead_width, lead_height), run(Lead, 1, lead_width, lead_height);
        if (lends) {
            const auto& now_ = *lending->now;
            const One one{0, now_.width, now_.height, lent_then ? 3u : 1u, frame.parts[other], now_.place[drawn], lent_then ? lending->then->place[other] : now_.place[drawn]};
            list->SetPipelineState(passes_[Lend].Get());
            list->SetComputeRoot32BitConstants(0, sizeof one / sizeof(UINT), &one, 0);
            list->Dispatch((now_.width + 7) / 8, (now_.height + 7) / 8, 1);
            made.lent = true;
        }
        wall();
        auto turn = Change(made_.Get(), kWrite, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(1, &turn);
        const auto source = Part(made_.Get()), pair = Part(picture);
        list->CopyTextureRegion(&pair, other * W_, 0, 0, &source, nullptr);
        std::swap(turn.Transition.StateBefore, turn.Transition.StateAfter);
        list->ResourceBarrier(1, &turn);
    } else {
        wall();
        // Only the first pair after a single eye: the game's motion leads from both eyes to that one.
        for (unsigned set = 0; set < 2 && !made.given; ++set) use(set), run(Lead, 0, lead_width, lead_height);
        wall();
    }
    if (clock_) {
        list->EndQuery(clock_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, frame_turn * 2 + 1);
        list->ResolveQueryData(clock_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, frame_turn * 2, 2, times_.Get(), UINT64{frame_turn} * 2 * sizeof(UINT64));
    }

    for (unsigned side = 0; side < 2 && !made.given; ++side) {
        const auto& eye = frame.eyes[side];
        const auto& spans = frame.drawn[side] ? eye.drawn : eye.shown;
        made.eyes[side].drawn = spans;
        made.eyes[side].drawn_before = was.eyes[side].shown;
        made.eyes[side].near_plane = eye.near_plane;
        made.eyes[side].camera = Camera(eye, spans, was.eyes[side], lead_width, lead_height);
    }
    last_ = frame;
    return true;
}

UINT EyeBuild::microseconds() const {
    if (!clock_ || !ticks_) return 0;
    const auto at = (turn_ + kInFlight / 2) % kInFlight;  // long finished
    const auto from = read_[at * 2], to = read_[at * 2 + 1];
    return to > from && to - from < ticks_ ? static_cast<UINT>((to - from) * 1000000 / ticks_) : 0;
}

}  // namespace render
