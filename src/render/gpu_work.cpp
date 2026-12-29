#include "render/gpu_work.h"

#include <algorithm>
#include <utility>

namespace render {

std::unique_ptr<GpuWork> GpuWork::Create(ID3D12Device* device, ID3D12CommandQueue* queue, std::string& error) {
    std::unique_ptr<GpuWork> work(new GpuWork);
    work->queue_ = queue;
    const auto kind = queue->GetDesc().Type;
    bool made = SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&work->fence_)));
    for (auto& allocator : work->allocators_) {
        made = made && SUCCEEDED(device->CreateCommandAllocator(kind, IID_PPV_ARGS(&allocator)));
    }
    made = made && SUCCEEDED(device->CreateCommandList(0, kind, work->allocators_[0].Get(),
                                                       nullptr, IID_PPV_ARGS(&work->list_)));
    if (!made || FAILED(work->list_->Close())) {
        error = "the graphics card gives no command list";
        return nullptr;
    }
    work->OpenClock(device);
    return work;
}

void GpuWork::OpenClock(ID3D12Device* device) {
    const D3D12_QUERY_HEAP_DESC clock{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 2 * kAhead, 0};
    const D3D12_HEAP_PROPERTIES readback{D3D12_HEAP_TYPE_READBACK};
    const D3D12_RESOURCE_DESC times{D3D12_RESOURCE_DIMENSION_BUFFER, 0, 2 * kAhead * sizeof(UINT64), 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0},
                                    D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    void* seen = nullptr;
    if (FAILED(queue_->GetTimestampFrequency(&ticks_)) || !ticks_ || FAILED(device->CreateQueryHeap(&clock, IID_PPV_ARGS(&clock_))) ||
        FAILED(device->CreateCommittedResource(&readback, D3D12_HEAP_FLAG_NONE, &times, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                               IID_PPV_ARGS(&times_))) || FAILED(times_->Map(0, nullptr, &seen))) clock_.Reset();
    else seen_ = static_cast<const UINT64*>(seen);
}

void GpuWork::ReadClock(UINT64 place) {
    if (!std::exchange(timed_[place], false)) return;
    const auto began = seen_[place * 2], ended = seen_[place * 2 + 1];
    if (ended <= began) return;
    low_us_ = std::min(low_us_, static_cast<UINT>(std::min<UINT64>((ended - began) * 1'000'000 / ticks_, 1'000'000)));
    if (++count_ < kTimed) return;
    least_us_ = std::exchange(low_us_, UINT_MAX);
    count_ = 0;
}

GpuWork::~GpuWork() { Wait(); }

bool GpuWork::After(const GpuWork& other) { return !other.submitted_ || SUCCEEDED(queue_->Wait(other.fence_.Get(), other.submitted_)); }

void GpuWork::Wait() {
    waits_ += submitted_ > 0;
    if (fence_ && submitted_ > 0 && !retired()) fence_->SetEventOnCompletion(submitted_, nullptr);  // no event: returns when done
}

bool GpuWork::retired() const { return finished(submitted_); }

bool GpuWork::finished(UINT64 list) const {
    if (!fence_) return true;
    const UINT64 done = fence_->GetCompletedValue();
    return done == UINT64_MAX || (!signal_failed_ && done >= list);
}

bool GpuWork::Available(bool world, std::string* error) const {
    const UINT64 done = fence_ ? fence_->GetCompletedValue() : UINT64_MAX;
    if (!signal_failed_ && done != UINT64_MAX) return done >= ReuseAfter(world);
    if (error) *error = "the graphics card is gone";
    return false;
}

bool GpuWork::TryOverlay(const std::function<void(ID3D12GraphicsCommandList*)>& record, std::string& error) {
    return Submit(record, error, false);
}

bool GpuWork::Run(const std::function<void(ID3D12GraphicsCommandList*)>& record, std::string& error) {
    return Submit(record, error, true);
}

bool GpuWork::Submit(const std::function<void(ID3D12GraphicsCommandList*)>& record, std::string& error, bool wait) {
    const UINT64 done = fence_->GetCompletedValue();
    if (signal_failed_ || done == UINT64_MAX) {
        error = "the graphics card is gone";
        return false;
    }
    // A null event asks the driver to block. Avoid that call altogether when the allocator has already retired.
    const auto target = ReuseAfter(wait);
    if (done < target) {
        if (!wait) return false;
        ++allocator_waits_;
        if (FAILED(fence_->SetEventOnCompletion(target, nullptr)) || !available()) {
            error = "the graphics card did not release the command allocator";
            return false;
        }
    }
    const auto place = submitted_ % kAhead;
    ReadClock(place);
    ID3D12CommandAllocator* allocator = allocators_[place].Get();
    if (FAILED(allocator->Reset()) || FAILED(list_->Reset(allocator, nullptr))) {
        error = "the graphics card takes no more work";
        return false;
    }
    const bool timed = wait && clock_;  // the main pictures
    if (timed) list_->EndQuery(clock_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, static_cast<UINT>(place) * 2);
    record(list_.Get());
    if (timed) {
        list_->EndQuery(clock_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, static_cast<UINT>(place) * 2 + 1);
        list_->ResolveQueryData(clock_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, static_cast<UINT>(place) * 2, 2, times_.Get(), place * 2 * sizeof(UINT64));
    }
    if (FAILED(list_->Close())) {
        error = "the graphics card refuses what was drawn";
        return false;
    }
    ID3D12CommandList* lists[] = {list_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    if (FAILED(queue_->Signal(fence_.Get(), ++submitted_))) {
        --submitted_;
        signal_failed_ = true;
        error = "the graphics card is gone";
        return false;
    }
    timed_[place] = timed;
    return true;
}

}  // namespace render
