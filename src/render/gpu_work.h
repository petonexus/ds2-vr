// The mod's own command lists on one queue, of its kind. The GPU never works on one after its GpuWork is gone.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <functional>
#include <memory>
#include <string>

namespace render {

class GpuWork {
public:
    // Null, with the reason in `error`, when the device refuses.
    static std::unique_ptr<GpuWork> Create(ID3D12Device* device, ID3D12CommandQueue* queue, std::string& error);
    ~GpuWork();  // waits for everything that was submitted
    GpuWork(const GpuWork&) = delete;
    GpuWork& operator=(const GpuWork&) = delete;

    // Records one list and submits it. Waits first only when the GPU is kAhead lists behind.
    bool Run(const std::function<void(ID3D12GraphicsCommandList*)>& record, std::string& error);
    // Optional layers leave one allocator free for the next main picture. A busy queue is not a graphics error.
    bool TryOverlay(const std::function<void(ID3D12GraphicsCommandList*)>& record, std::string& error);
    // What is submitted here from now on waits, on the card, for all that `other` has submitted. False: the card is gone.
    bool After(const GpuWork& other);
    // Until the GPU has finished everything submitted so far.
    void Wait();
    bool retired() const;  // nonblocking, including a removed device
    UINT64 submitted() const { return submitted_; }  // the number of the latest list
    UINT64 allocator_waits() const { return allocator_waits_; }  // blocking fence calls made to reuse a list's memory
    UINT64 waits() const { return waits_; }  // calls of Wait after something was submitted
    bool finished(UINT64 list) const;  // nonblocking: what that list and those before it read can go
    bool available(std::string* error = nullptr) const { return Available(true, error); }
    // What a list of Run takes on the card, in microseconds: the least of the last kTimed of them, 0 before. The card divides its time
    // between queues when it is full, and a list then takes as much longer: the least is the one that had the card to itself.
    UINT least_us() const { return least_us_; }
    static constexpr UINT kTimed = 90;
    bool overlay_available() const { return Available(false, nullptr); }  // leave the last allocator for the world

private:
    GpuWork() = default;
    // A headset at 90 Hz behind a game that keeps the queue busy for 30 ms has three lists waiting, and more at times.
    static constexpr UINT64 kAhead = 6;
    UINT64 ReuseAfter(bool world) const {
        const auto capacity = world ? kAhead : kAhead - 1;
        return submitted_ < capacity ? 0 : submitted_ - capacity + 1;
    }
    bool Available(bool world, std::string* error) const;
    bool Submit(const std::function<void(ID3D12GraphicsCommandList*)>& record, std::string& error, bool wait);
    void OpenClock(ID3D12Device* device);
    void ReadClock(UINT64 place);  // the card is done with the list that had this place last

    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocators_[kAhead];
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    UINT64 submitted_ = 0;
    UINT64 allocator_waits_ = 0, waits_ = 0;
    // Two times for each place. Without them nothing is told and nothing else changes.
    Microsoft::WRL::ComPtr<ID3D12QueryHeap> clock_;
    Microsoft::WRL::ComPtr<ID3D12Resource> times_;
    const UINT64* seen_ = nullptr;  // times_, mapped for as long as it is there
    UINT64 ticks_ = 0;              // a second
    bool timed_[kAhead]{};
    UINT least_us_ = 0, low_us_ = UINT_MAX, count_ = 0;
    bool signal_failed_ = false;
};

}  // namespace render
