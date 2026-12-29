#include "render/part_motion.h"

#include <combaseapi.h>
#include <wrl/client.h>

#include <utility>

#include "PartMotionCS.h"
#include "render/eye_output.h"

using Microsoft::WRL::ComPtr;

namespace render {
namespace {

struct Setup {
    UINT size[2], corner[2];
    PartMove move;
};

// What the pass needs, for one device. The game's picture holds it too, so that the card can end what it does when this version of the mod is gone.
struct Pass {
    static constexpr UINT kEach = 2, kTables = 2 * 24;  // two for a pair. The card is never this many pairs behind the game
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> program;
    ComPtr<ID3D12DescriptorHeap> tables;
    std::array<GUID, 3> names{};  // of this version of the mod
    UINT next = 0;

    bool Make(ID3D12Resource* picture) {
        ComPtr<ID3D12Device> has;
        if (FAILED(picture->GetDevice(IID_PPV_ARGS(&has)))) return false;
        if (has == device) return Leave(picture);
        *this = {};
        const D3D12_DESCRIPTOR_RANGE ranges[]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0}, {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 1}};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants = {0, 0, sizeof(Setup) / sizeof(UINT)};
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable = {2, ranges};
        const D3D12_ROOT_SIGNATURE_DESC desc{2, params, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> binary;
        if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &binary, nullptr)) ||
            FAILED(has->CreateRootSignature(0, binary->GetBufferPointer(), binary->GetBufferSize(), IID_PPV_ARGS(&root)))) return false;
        D3D12_COMPUTE_PIPELINE_STATE_DESC compute{};
        compute.pRootSignature = root.Get();
        compute.CS = {PartMotionCS, sizeof PartMotionCS};
        const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kTables * kEach, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        if (FAILED(has->CreateComputePipelineState(&compute, IID_PPV_ARGS(&program))) || FAILED(has->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&tables)))) return false;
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
        const std::array<IUnknown*, 3> held{root.Get(), tables.Get(), program.Get()};
        for (std::size_t i = 0; i < held.size(); ++i)
            if (FAILED(picture->SetPrivateDataInterface(names[i], held[i]))) return false;
        return true;
    }
};
Pass g_pass;  // the game's render thread

}  // namespace

bool TakeMoved(ID3D12GraphicsCommandList* list, ID3D12Resource* picture, ID3D12Resource* whole, const MiddlePlace& place, const PartMove& move, ID3D12Resource* part, std::string& why) {
    const auto from = whole->GetDesc(), to = part->GetDesc();
    if (!(to.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) || place.left + place.width > from.Width || place.top + place.height > from.Height ||
        place.width > to.Width || place.height > to.Height) return why = "no room for the motion of a part", false;
    if (!g_pass.Make(picture)) return why = "no pass for the motion of a part", false;
    const auto step = g_pass.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto cpu = g_pass.tables->GetCPUDescriptorHandleForHeapStart();
    auto gpu = g_pass.tables->GetGPUDescriptorHandleForHeapStart();
    cpu.ptr += SIZE_T{g_pass.next} * Pass::kEach * step;
    gpu.ptr += UINT64{g_pass.next} * Pass::kEach * step;
    g_pass.next = (g_pass.next + 1) % Pass::kTables;
    D3D12_SHADER_RESOURCE_VIEW_DESC read{};
    read.Format = from.Format;
    read.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    read.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    read.Texture2D.MipLevels = 1;
    g_pass.device->CreateShaderResourceView(whole, &read, cpu);
    cpu.ptr += step;
    D3D12_UNORDERED_ACCESS_VIEW_DESC write{};
    write.Format = to.Format;
    write.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    g_pass.device->CreateUnorderedAccessView(part, nullptr, &write, cpu);

    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {part, 0, kEyeInputState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS};
    list->ResourceBarrier(1, &barrier);
    ID3D12DescriptorHeap* heaps[]{g_pass.tables.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(g_pass.root.Get());
    list->SetPipelineState(g_pass.program.Get());
    const Setup setup{{place.width, place.height}, {place.left, place.top}, move};
    list->SetComputeRoot32BitConstants(0, sizeof setup / sizeof(UINT), &setup, 0);
    list->SetComputeRootDescriptorTable(1, gpu);
    list->Dispatch((place.width + 7) / 8, (place.height + 7) / 8, 1);
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    list->ResourceBarrier(1, &barrier);
    return true;
}

}  // namespace render
