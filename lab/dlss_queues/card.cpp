#include "card.h"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>

#include "QueuesFullVS.h"
#include "QueuesHeavyPS.h"
#include "QueuesInputsCS.h"
#include "QueuesNoiseCS.h"
#include "QueuesSmallVS.h"
#include "QueuesStandInCS.h"

namespace queues {
namespace {

constexpr UINT kTables = 64;
constexpr DWORD kCardMs = 4000;       // Windows itself gives a card up after two seconds in one list
constexpr DWORD kSoftwareMs = 60000;  // a processor with other work takes what it takes

}  // namespace

void Must(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(std::string("failed: ") + what);
}

void GiveUp(const char* why) {
    std::printf("FAIL: %s\n", why);
    std::fflush(stdout);
    std::_Exit(1);
}

void Barrier(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list->ResourceBarrier(1, &barrier);
}

Lane::Lane(ID3D12Device* device, D3D12_COMMAND_LIST_TYPE type, DWORD patience_ms) : device_(device), patience_ms_(patience_ms) {
    const D3D12_COMMAND_QUEUE_DESC queue{type};
    Must(SUCCEEDED(device->CreateCommandQueue(&queue, IID_PPV_ARGS(&queue_))), "a queue");
    Must(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_))), "a fence");
    for (Memory& memory : memory_) Must(SUCCEEDED(device->CreateCommandAllocator(type, IID_PPV_ARGS(&memory.allocator))), "memory for a list");
    Must(SUCCEEDED(device->CreateCommandList(0, type, memory_[0].allocator.Get(), nullptr, IID_PPV_ARGS(&list_))) && SUCCEEDED(list_->Close()), "a list");
    const D3D12_QUERY_HEAP_DESC clock{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, kStamps, 0};
    Must(SUCCEEDED(device->CreateQueryHeap(&clock, IID_PPV_ARGS(&clock_))), "a clock");
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
    const D3D12_RESOURCE_DESC times{D3D12_RESOURCE_DIMENSION_BUFFER, 0, kStamps * sizeof(UINT64), 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                                    D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    Must(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &times, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&times_))),
         "room for the times");
    UINT64 rate = 0;
    Must(SUCCEEDED(queue_->GetTimestampFrequency(&rate)) && rate, "the clock's rate");
    us_per_tick_ = 1e6 / static_cast<double>(rate);
}

void Lane::WaitFor(UINT64 value) {
    if (fence_->GetCompletedValue() < value) {
        const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (FAILED(fence_->SetEventOnCompletion(value, event)) || WaitForSingleObject(event, patience_ms_) != WAIT_OBJECT_0) GiveUp("the card does not answer");
        CloseHandle(event);
    }
    if (FAILED(device_->GetDeviceRemovedReason())) GiveUp("Windows took the card away");
}

ID3D12GraphicsCommandList* Lane::Open() {
    Memory& memory = memory_[next_];
    WaitFor(memory.used);
    Must(SUCCEEDED(memory.allocator->Reset()) && SUCCEEDED(list_->Reset(memory.allocator.Get(), nullptr)), "a list opens");
    return list_.Get();
}

void Lane::Stamp(UINT slot) {
    list_->EndQuery(clock_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, slot);
    stamped_.push_back(slot);
}

UINT64 Lane::Send() {
    for (const UINT slot : stamped_) list_->ResolveQueryData(clock_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, slot, 1, times_.Get(), slot * sizeof(UINT64));
    stamped_.clear();
    Must(SUCCEEDED(list_->Close()), "a list closes");
    ID3D12CommandList* lists[]{list_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    Must(SUCCEEDED(queue_->Signal(fence_.Get(), ++sent_)), "the queue says when");
    memory_[next_].used = sent_;
    next_ = (next_ + 1) % memory_.size();
    return sent_;
}

void Lane::After(const Lane& other) { Must(SUCCEEDED(queue_->Wait(other.fence_.Get(), other.sent_)), "one queue waits for the other"); }

void Lane::Idle() { WaitFor(sent_); }

double Lane::Us(UINT from, UINT to) const {
    const UINT64* ticks = nullptr;
    Must(SUCCEEDED(times_->Map(0, nullptr, reinterpret_cast<void**>(const_cast<UINT64**>(&ticks)))), "the times");
    const double us = (static_cast<double>(ticks[to]) - static_cast<double>(ticks[from])) * us_per_tick_;
    const D3D12_RANGE nothing{};
    times_->Unmap(0, &nothing);
    return us;
}

Card::Card(IDXGIAdapter* adapter) {
    Must(SUCCEEDED(D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_))), "a Direct3D 12 device");
    adapter->QueryInterface(IID_PPV_ARGS(&adapter_));
    DXGI_ADAPTER_DESC2 about{};
    if (adapter_) adapter_->GetDesc2(&about);
    patience_ms_ = about.Flags & DXGI_ADAPTER_FLAG_SOFTWARE ? kSoftwareMs : kCardMs;

    const D3D12_DESCRIPTOR_RANGE ranges[]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, kReads, 0, 0, 0}, {D3D12_DESCRIPTOR_RANGE_TYPE_UAV, kWrites, 0, 0, kReads}};
    D3D12_ROOT_PARAMETER parameters[2]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[0].Constants = {0, 0, sizeof(Constants) / 4};
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[1].DescriptorTable = {2, ranges};
    D3D12_STATIC_SAMPLER_DESC smooth{};
    smooth.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    smooth.AddressU = smooth.AddressV = smooth.AddressW = D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
    smooth.MaxLOD = D3D12_FLOAT32_MAX;
    const D3D12_ROOT_SIGNATURE_DESC layout{2, parameters, 1, &smooth, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> bytes, error;
    Must(SUCCEEDED(D3D12SerializeRootSignature(&layout, D3D_ROOT_SIGNATURE_VERSION_1, &bytes, &error)) &&
             SUCCEEDED(device_->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(), IID_PPV_ARGS(&root_))),
         "the shaders' layout");

    const auto compute = [&](const BYTE* code, SIZE_T size, ComPtr<ID3D12PipelineState>& pass) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root_.Get();
        desc.CS = {code, size};
        Must(SUCCEEDED(device_->CreateComputePipelineState(&desc, IID_PPV_ARGS(&pass))), "a compute pass");
    };
    compute(QueuesInputsCS, sizeof QueuesInputsCS, inputs);
    compute(QueuesStandInCS, sizeof QueuesStandInCS, stand_in);
    compute(QueuesNoiseCS, sizeof QueuesNoiseCS, noise);

    D3D12_GRAPHICS_PIPELINE_STATE_DESC draw{};
    draw.pRootSignature = root_.Get();
    draw.VS = {QueuesFullVS, sizeof QueuesFullVS};
    draw.PS = {QueuesHeavyPS, sizeof QueuesHeavyPS};
    for (auto& target : draw.BlendState.RenderTarget) target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    draw.SampleMask = ~0u;
    draw.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    draw.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    draw.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    draw.NumRenderTargets = 2;
    draw.RTVFormats[0] = DXGI_FORMAT_R11G11B10_FLOAT;
    draw.RTVFormats[1] = DXGI_FORMAT_R8G8B8A8_UNORM;
    draw.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    draw.SampleDesc.Count = 1;
    Must(SUCCEEDED(device_->CreateGraphicsPipelineState(&draw, IID_PPV_ARGS(&heavy))), "the heavy pass");
    draw.VS = {QueuesSmallVS, sizeof QueuesSmallVS};
    draw.PS = {};
    draw.NumRenderTargets = 0;
    draw.RTVFormats[0] = draw.RTVFormats[1] = DXGI_FORMAT_UNKNOWN;
    draw.DepthStencilState = {TRUE, D3D12_DEPTH_WRITE_MASK_ALL, D3D12_COMPARISON_FUNC_GREATER};
    Must(SUCCEEDED(device_->CreateGraphicsPipelineState(&draw, IID_PPV_ARGS(&tiny))), "the pass of small triangles");

    const D3D12_DESCRIPTOR_HEAP_DESC heap{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kTables * (kReads + kWrites), D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    Must(SUCCEEDED(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&heap_))), "room for the textures' names");
    step_ = device_->GetDescriptorHandleIncrementSize(heap.Type);
}

double Card::MemoryMb() const {
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if (adapter_) adapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info);
    return static_cast<double>(info.CurrentUsage) / (1024.0 * 1024.0);
}

ComPtr<ID3D12Resource> Card::Texture(DXGI_FORMAT format, UINT width, UINT height, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, width, height, 1, 1, format, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, flags};
    ComPtr<ID3D12Resource> texture;
    Must(SUCCEEDED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&texture))), "a texture");
    return texture;
}

ComPtr<ID3D12Resource> Card::Readback(UINT64 bytes) {
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
    const D3D12_RESOURCE_DESC desc{D3D12_RESOURCE_DIMENSION_BUFFER, 0, bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                   D3D12_RESOURCE_FLAG_NONE};
    ComPtr<ID3D12Resource> buffer;
    Must(SUCCEEDED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&buffer))),
         "room to read a picture");
    return buffer;
}

Card::Table Card::Textures(std::initializer_list<ID3D12Resource*> reads, std::initializer_list<ID3D12Resource*> writes) {
    Must(tables_ < kTables && reads.size() <= kReads && writes.size() <= kWrites, "room for one more table");
    const UINT first = tables_++ * (kReads + kWrites);
    const auto at = [&](UINT i) { return D3D12_CPU_DESCRIPTOR_HANDLE{heap_->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T{first + i} * step_}; };
    D3D12_SHADER_RESOURCE_VIEW_DESC no_read{DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
    no_read.Texture2D.MipLevels = 1;
    const D3D12_UNORDERED_ACCESS_VIEW_DESC no_write{DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_UAV_DIMENSION_TEXTURE2D};
    for (UINT i = 0; i < kReads; ++i) {
        if (i < reads.size()) device_->CreateShaderResourceView(reads.begin()[i], nullptr, at(i));
        else device_->CreateShaderResourceView(nullptr, &no_read, at(i));
    }
    for (UINT i = 0; i < kWrites; ++i) {
        if (i < writes.size()) device_->CreateUnorderedAccessView(writes.begin()[i], nullptr, nullptr, at(kReads + i));
        else device_->CreateUnorderedAccessView(nullptr, nullptr, &no_write, at(kReads + i));
    }
    return {heap_->GetGPUDescriptorHandleForHeapStart().ptr + UINT64{first} * step_};
}

void Card::Compute(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pass, Table table, const Constants& constants) {
    ID3D12DescriptorHeap* heaps[]{heap_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root_.Get());
    list->SetPipelineState(pass);
    list->SetComputeRoot32BitConstants(0, sizeof constants / 4, &constants, 0);
    list->SetComputeRootDescriptorTable(1, table);
}

void Card::Draw(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pass, Table table, const Constants& constants) {
    ID3D12DescriptorHeap* heaps[]{heap_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetGraphicsRootSignature(root_.Get());
    list->SetPipelineState(pass);
    list->SetGraphicsRoot32BitConstants(0, sizeof constants / 4, &constants, 0);
    list->SetGraphicsRootDescriptorTable(1, table);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

}  // namespace queues
