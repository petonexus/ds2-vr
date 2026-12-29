// A marker on the game's own command list. A fence on an unrelated queue cannot release these contexts.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

namespace ds2::fsr {

class Completion {
public:
    using List = Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList2>;
    static bool Supported(ID3D12Device* device) {
        D3D12_FEATURE_DATA_D3D12_OPTIONS3 options{};
        return device && SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS3, &options, sizeof(options))) &&
               (options.WriteBufferImmediateSupportFlags & D3D12_COMMAND_LIST_SUPPORT_FLAG_DIRECT);
    }

    List Prepare(ID3D12GraphicsCommandList* commands, ID3D12Device* device) {
        List list;
        if (commands->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT || FAILED(commands->QueryInterface(IID_PPV_ARGS(&list)))) return {};
        if (memory_) return list;
        if (!Supported(device)) return {};
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = 64;
        buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
        buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
        const D3D12_RANGE first{0, sizeof(UINT)};
        void* mapped = nullptr;
        if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
                                                    nullptr, IID_PPV_ARGS(&memory_))) ||
            !memory_->GetGPUVirtualAddress() || FAILED(memory_->Map(0, &first, &mapped)) || !mapped) {
            memory_.Reset();
            return {};
        }
        at_ = static_cast<const volatile UINT*>(mapped);
        return list;
    }

    // MARKER_OUT is written when work recorded before it is complete. Never recycle a value.
    void Sent(ID3D12GraphicsCommandList2* list) {
        const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER mark{memory_->GetGPUVirtualAddress(), ++last_};
        const auto mode = D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_OUT;
        list->WriteBufferImmediate(1, &mark, &mode);
    }

    bool Finished() const { return !last_ || (at_ && *at_ == last_); }

    void Clear() {
        if (!Finished()) memory_.Detach();  // pending work still owns the destination until process exit
        memory_.Reset();
        at_ = nullptr;
        last_ = 0;
    }

private:
    Microsoft::WRL::ComPtr<ID3D12Resource> memory_;
    const volatile UINT* at_ = nullptr;
    UINT last_ = 0;
};

}  // namespace ds2::fsr
