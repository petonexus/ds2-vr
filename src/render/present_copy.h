// One captured presentation on the queue that owns the swapchain. Only the caller of Submit touches the backbuffer.
#pragma once

#include <d3d12.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <filesystem>
#include <memory>
#include <string>

namespace render {

// The format of a copy that can be read both as it is and through an sRGB view.
DXGI_FORMAT CopyFormat(DXGI_FORMAT source);

class PresentCopy {
public:
    // Creates an independent GPU texture in the same format family, plus a command list and a fence before Present.
    static std::unique_ptr<PresentCopy> Create(ID3D12Device* device, ID3D12CommandQueue* queue,
                                               const DXGI_SWAP_CHAIN_DESC1& description, HRESULT& result);
    // Inserts PRESENT -> COPY_SOURCE -> PRESENT and a copy between them. Never waits.
    HRESULT Submit(ID3D12Resource* backbuffer);
    bool Ready() const;
    // False while the queue might still use the resources. A failed signal is deliberately not treated as complete.
    bool CanDiscard() const;
    // Read the copied texture only, using a second submission on the same queue, and wait on the command thread.
    bool Save(const std::filesystem::path& path, DWORD wait_ms, std::string& error);
    ID3D12Resource* texture() const { return texture_.Get(); }

private:
    PresentCopy() = default;
    HRESULT Execute(UINT64 value);

    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    Microsoft::WRL::ComPtr<ID3D12Resource> texture_;
    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator_;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    DXGI_FORMAT source_format_ = DXGI_FORMAT_UNKNOWN;
    // Ownership of the command list moves to the command thread only after Submit has returned.
    UINT64 submitted_ = 0;
    bool no_signal_ = false;
    // Retained through a readback timeout until the GPU retires the second submission.
    std::unique_ptr<class Snapshot> readback_;

public:
    ~PresentCopy();
};

}  // namespace render
