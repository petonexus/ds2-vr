// A diagnostic HUD copy can outlive its command and the offered interface.
#pragma once

#include <atomic>
#include <memory>
#include <mutex>

#include "ds2/subtitles.h"
#include "render/snapshot.h"

namespace ds2 {

class HudCapture {
public:
    struct Copy {
        InterfaceShot source;
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
        Microsoft::WRL::ComPtr<ID3D12Fence> fence;
        Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue;
        std::unique_ptr<render::Snapshot> snapshot;
        std::string error;
        GUID retention{};
        bool submitted = false, marked = false;

        ~Copy();
        bool Secure();
        bool Retired() const;
    };

    // The presenting thread never waits for a command, a fence or another chain.
    std::uint64_t wanted() const { return requested_; }
    void Supply(std::uint64_t ticket, const live::Presented& frame, const InterfaceShot& shot);

    // The command thread. A timeout gives up the name of a file, never storage still used by the GPU.
    std::uint64_t Request(std::optional<std::uint64_t> after_composite = {});
    std::unique_ptr<Copy> Take(std::uint64_t ticket);
    void Cancel(std::uint64_t ticket);
    void Stop(unsigned timeout_ms = 1000);  // only explicit shutdown, after host callbacks and commands have drained

private:
    std::atomic<std::uint64_t> requested_ = 0;
    std::mutex lock_;
    std::uint64_t generation_ = 0, active_ = 0;
    std::optional<std::uint64_t> after_composite_;
    std::unique_ptr<Copy> copy_;
};

}  // namespace ds2
