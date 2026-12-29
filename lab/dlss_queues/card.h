// One device with two queues: the one that draws, and one that only computes.
#pragma once

#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <vector>

namespace queues {

using Microsoft::WRL::ComPtr;

void Must(bool ok, const char* what);  // throws std::runtime_error

// Ends the program on the spot, with no destructor: the card may still be at work on what they would take away.
[[noreturn]] void GiveUp(const char* why);

// A queue with its own lists, its own clock, and a fence that says how far it is.
class Lane {
public:
    static constexpr UINT kStamps = 512;

    // Gives up when the card is not done after `patience_ms`.
    Lane(ID3D12Device* device, D3D12_COMMAND_LIST_TYPE type, DWORD patience_ms);

    ID3D12GraphicsCommandList* Open();           // waits for the card only when all the lists are still in use
    void Stamp(UINT slot);                       // the time, once what is in the open list so far is done
    UINT64 Send();                               // hands the open list in; the fence reaches this number after it
    void After(const Lane& other);               // what is sent from now on starts when all that `other` was sent is done
    void Idle();                                 // until the card has done all of it
    double Us(UINT from, UINT to) const;         // between two stamps, after Idle

    ID3D12CommandQueue* queue() const { return queue_.Get(); }
    UINT64 sent() const { return sent_; }
    UINT64 done() const { return fence_->GetCompletedValue(); }

private:
    struct Memory {
        ComPtr<ID3D12CommandAllocator> allocator;
        UINT64 used = 0;
    };
    void WaitFor(UINT64 value);

    ComPtr<ID3D12Device> device_;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<ID3D12GraphicsCommandList> list_;
    ComPtr<ID3D12Fence> fence_;
    ComPtr<ID3D12QueryHeap> clock_;
    ComPtr<ID3D12Resource> times_;
    std::array<Memory, 12> memory_;
    std::size_t next_ = 0;
    UINT64 sent_ = 0;
    std::vector<UINT> stamped_;
    double us_per_tick_ = 0;
    const DWORD patience_ms_;
};

// The shaders and what they read and write. Every table has kReads textures to read, then kWrites to write.
class Card {
public:
    static constexpr UINT kReads = 3, kWrites = 3;
    struct Constants {
        UINT size[2];
        float scale[2], jitter[2], pan[2], pan_before[2];
        UINT frame, reset, blemish, eye;
    };
    using Table = D3D12_GPU_DESCRIPTOR_HANDLE;

    explicit Card(IDXGIAdapter* adapter);

    ID3D12Device* device() const { return device_.Get(); }
    double MemoryMb() const;  // what this program holds on the card
    DWORD patience_ms() const { return patience_ms_; }

    ComPtr<ID3D12Resource> Texture(DXGI_FORMAT format, UINT width, UINT height, D3D12_RESOURCE_FLAGS flags,
                                   D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON);
    ComPtr<ID3D12Resource> Readback(UINT64 bytes);
    Table Textures(std::initializer_list<ID3D12Resource*> reads, std::initializer_list<ID3D12Resource*> writes);

    // Both leave the list ready for a Dispatch or a Draw.
    void Compute(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pass, Table table, const Constants& constants);
    void Draw(ID3D12GraphicsCommandList* list, ID3D12PipelineState* pass, Table table, const Constants& constants);

    ComPtr<ID3D12PipelineState> inputs, stand_in, noise, heavy, tiny;

private:
    ComPtr<ID3D12Device> device_;
    ComPtr<IDXGIAdapter3> adapter_;
    ComPtr<ID3D12RootSignature> root_;
    ComPtr<ID3D12DescriptorHeap> heap_;
    UINT step_ = 0, tables_ = 0;
    DWORD patience_ms_ = 0;
};

void Barrier(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to);

}  // namespace queues
