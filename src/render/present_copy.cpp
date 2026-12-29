#include "render/present_copy.h"

#include <limits>

#include "render/snapshot.h"

namespace render {

DXGI_FORMAT CopyFormat(DXGI_FORMAT source) {
    switch (source) {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return DXGI_FORMAT_R8G8B8A8_TYPELESS;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        return DXGI_FORMAT_B8G8R8A8_TYPELESS;
    default:
        return source;
    }
}

namespace {

D3D12_RESOURCE_BARRIER Transition(ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    return barrier;
}

}  // namespace

PresentCopy::~PresentCopy() = default;

std::unique_ptr<PresentCopy> PresentCopy::Create(ID3D12Device* device, ID3D12CommandQueue* queue,
                                                 const DXGI_SWAP_CHAIN_DESC1& description, HRESULT& result) {
    result = E_INVALIDARG;
    if (device->GetNodeCount() != 1 || queue->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT) return {};
    if (!description.Width || !description.Height || description.Format == DXGI_FORMAT_UNKNOWN ||
        description.Stereo || description.SampleDesc.Count != 1 || description.SampleDesc.Quality ||
        (description.Flags & (DXGI_SWAP_CHAIN_FLAG_HW_PROTECTED | DXGI_SWAP_CHAIN_FLAG_RESTRICTED_CONTENT))) return {};

    std::unique_ptr<PresentCopy> copy(new PresentCopy);
    copy->device_ = device;
    copy->queue_ = queue;
    copy->source_format_ = description.Format;
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC texture{};
    texture.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture.Width = description.Width;
    texture.Height = description.Height;
    texture.DepthOrArraySize = texture.MipLevels = 1;
    texture.Format = CopyFormat(description.Format);
    texture.SampleDesc.Count = 1;
    result = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture, D3D12_RESOURCE_STATE_COPY_DEST,
                                             nullptr, IID_PPV_ARGS(&copy->texture_));
    if (SUCCEEDED(result)) result = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&copy->fence_));
    if (SUCCEEDED(result)) {
        result = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&copy->allocator_));
    }
    if (SUCCEEDED(result)) result = device->CreateCommandList(queue->GetDesc().NodeMask, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                               copy->allocator_.Get(), nullptr, IID_PPV_ARGS(&copy->list_));
    return SUCCEEDED(result) ? std::move(copy) : nullptr;
}

HRESULT PresentCopy::Execute(UINT64 value) {
    const HRESULT closed = list_->Close();
    if (FAILED(closed)) return closed;
    ID3D12CommandList* lists[]{list_.Get()};
    no_signal_ = true;
    queue_->ExecuteCommandLists(1, lists);
    const HRESULT signal = queue_->Signal(fence_.Get(), value);
    if (SUCCEEDED(signal)) {
        submitted_ = value;
        no_signal_ = false;
    }
    return signal;
}

HRESULT PresentCopy::Submit(ID3D12Resource* backbuffer) {
    if (submitted_ || no_signal_) return E_UNEXPECTED;
    const auto source = backbuffer->GetDesc();
    const auto target = texture_->GetDesc();
    if (source.Dimension != target.Dimension || source.Width != target.Width || source.Height != target.Height ||
        source.Format != source_format_ || source.SampleDesc.Count != 1 || source.SampleDesc.Quality ||
        source.MipLevels != 1 || source.DepthOrArraySize != 1) return E_INVALIDARG;

    const auto borrow = Transition(backbuffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list_->ResourceBarrier(1, &borrow);
    list_->CopyResource(texture_.Get(), backbuffer);
    const auto give_back = Transition(backbuffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
    list_->ResourceBarrier(1, &give_back);
    return Execute(1);
}

bool PresentCopy::Ready() const {
    if (no_signal_ || !submitted_) return false;
    const auto retired = fence_->GetCompletedValue();
    return retired != std::numeric_limits<UINT64>::max() && retired >= submitted_;
}

bool PresentCopy::CanDiscard() const {
    if (no_signal_) return false;
    return !submitted_ || fence_->GetCompletedValue() >= submitted_;
}

bool PresentCopy::Save(const std::filesystem::path& path, DWORD wait_ms, std::string& error) {
    if (!Ready() || submitted_ != 1) {
        error = "the presentation copy is not ready";
        return false;
    }
    if (FAILED(allocator_->Reset()) || FAILED(list_->Reset(allocator_.Get(), nullptr))) {
        error = "the device did not open a readback list";
        return false;
    }
    const auto end = GetTickCount64() + wait_ms;
    readback_ = Snapshot::Record(device_.Get(), list_.Get(), texture_.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST, error);
    if (!readback_) return false;
    if (FAILED(Execute(2))) {
        error = "the device did not submit readback";
        return false;
    }

    while (!Ready()) {
        if (GetTickCount64() >= end || fence_->GetCompletedValue() == std::numeric_limits<UINT64>::max()) {
            error = "the presentation readback did not complete";
            return false;
        }
        Sleep(1);
    }
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(com)) {
        error = "the command thread could not initialize COM for the PNG";
        return false;
    }
    const bool saved = readback_->Save(path, error);
    CoUninitialize();
    readback_.reset();
    return saved;
}

}  // namespace render
