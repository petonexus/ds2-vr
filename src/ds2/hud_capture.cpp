#include "ds2/hud_capture.h"

namespace ds2 {

bool HudCapture::Copy::Secure() {
    // A slow capture may span several DLL versions. The native queue holds the
    // fence and the fence holds the resources. No destructor in the mod owns
    // the last reference while the GPU can still read them.
    const auto keep = [&](IUnknown* item) {
        GUID key{};
        return SUCCEEDED(CoCreateGuid(&key)) && SUCCEEDED(fence->SetPrivateDataInterface(key, item));
    };
    return keep(source.picture.Get()) && keep(snapshot->readback()) && keep(allocator.Get()) && keep(list.Get()) &&
           SUCCEEDED(CoCreateGuid(&retention)) && SUCCEEDED(queue->SetPrivateDataInterface(retention, fence.Get()));
}

HudCapture::Copy::~Copy() {
    // An overdue submission or a failed marker keeps the reservation until the queue goes away.
    if (submitted && Retired()) queue->SetPrivateData(retention, 0, nullptr);
}

bool HudCapture::Copy::Retired() const {
    if (!submitted) return true;
    const auto done = fence->GetCompletedValue();
    return done == UINT64_MAX || (marked && done >= 1);
}

std::uint64_t HudCapture::Request(std::optional<std::uint64_t> after_composite) {
    const std::unique_lock lock(lock_, std::try_to_lock);
    if (!lock || active_ || (copy_ && !copy_->Retired())) return 0;
    copy_.reset();
    if (!++generation_) ++generation_;
    active_ = generation_;
    after_composite_ = after_composite;
    requested_ = active_;
    return active_;
}

void HudCapture::Cancel(std::uint64_t ticket) {
    const std::lock_guard lock(lock_);
    if (active_ == ticket) requested_ = active_ = 0;
}

std::unique_ptr<HudCapture::Copy> HudCapture::Take(std::uint64_t ticket) {
    const std::unique_lock lock(lock_, std::try_to_lock);
    if (!lock || !ticket || ticket != active_ || !copy_ || !copy_->Retired()) return {};
    active_ = 0;
    if (copy_->submitted && copy_->fence->GetCompletedValue() == UINT64_MAX) copy_->error = "graphics device removed";
    return std::move(copy_);
}

void HudCapture::Supply(std::uint64_t ticket, const live::Presented& frame, const InterfaceShot& shot) {
    if (!ticket || !frame.queue || !shot.OnDevice(frame.device)) return;
    // A different queue may present while the diagnostic is waiting. Reject it before
    // claiming the ticket, even if the last offered texture still matches the device.
    if (frame.queue->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT) return;
    Microsoft::WRL::ComPtr<IUnknown> expected, owner;
    if (FAILED(frame.device->QueryInterface(IID_PPV_ARGS(&expected))) ||
        FAILED(frame.queue->GetDevice(IID_PPV_ARGS(&owner))) || owner != expected) return;
    const std::unique_lock lock(lock_, std::try_to_lock);
    if (!lock || ticket != requested_ || copy_ || (after_composite_ && shot.composite <= *after_composite_)) return;
    requested_ = 0;
    copy_ = std::make_unique<Copy>();
    auto& item = *copy_;
    item.source = shot;
    if (FAILED(frame.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&item.allocator))) ||
        FAILED(frame.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, item.allocator.Get(), nullptr,
                                               IID_PPV_ARGS(&item.list))) ||
        FAILED(frame.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&item.fence)))) {
        item.error = "the device made no list to copy the interface with";
        return;
    }
    item.snapshot = render::Snapshot::Record(frame.device, item.list.Get(), shot.picture.Get(), 0, shot.state, item.error);
    if (FAILED(item.list->Close())) item.error = "the copy of the interface did not close";
    if (!item.snapshot || !item.error.empty()) return;
    ID3D12CommandList* lists[]{item.list.Get()};
    item.queue = frame.queue;
    if (!item.Secure()) {
        item.error = "the queue could not retain the interface copy";
        return;
    }
    item.submitted = true;
    item.queue->ExecuteCommandLists(1, lists);
    item.marked = SUCCEEDED(item.queue->Signal(item.fence.Get(), 1));
    if (!item.marked) item.error = "the copy of the interface was not marked";
}

void HudCapture::Stop(unsigned timeout_ms) {
    const std::lock_guard lock(lock_);
    requested_ = active_ = 0;
    if (copy_ && !copy_->Retired()) {
        // A failed marker gives no permission to free a command list. Try to fence that
        // same submission during shutdown. No new work or picture is sent.
        if (!copy_->marked) copy_->marked = SUCCEEDED(copy_->queue->Signal(copy_->fence.Get(), 1));
        const auto until = GetTickCount64() + timeout_ms;
        while (copy_->marked && !copy_->Retired() && GetTickCount64() < until) Sleep(1);
    }
    copy_.reset();
}

}  // namespace ds2
