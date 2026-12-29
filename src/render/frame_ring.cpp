#include "render/frame_ring.h"

#include "render/keep_on_card.h"
#include "render/present_copy.h"

namespace render {
namespace {

void Change(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list->ResourceBarrier(1, &barrier);
}

}  // namespace

std::unique_ptr<FrameRing> FrameRing::Create(ID3D12Device* device, ID3D12CommandQueue* queue, std::string& error, bool apart) {
    std::unique_ptr<FrameRing> ring(new FrameRing);
    if (apart) ring->used_ = ring->slots_.size();
    ring->apart_ = apart;
    ring->device_ = device;
    ring->queue_ = queue;
    bool made = device && queue && queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT &&
                SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&ring->fence_)));
    for (std::size_t i = 0; i < ring->used_; ++i) {
        auto& slot = ring->slots_[i];
        made = made && SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&slot.allocator))) &&
               SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot.allocator.Get(), nullptr,
                                                   IID_PPV_ARGS(&slot.list))) && SUCCEEDED(slot.list->Close());
    }
    if (made) return ring;
    error = "the graphics card gives nothing to copy the game's picture with";
    return nullptr;
}

FrameRing::~FrameRing() {
    if (fence_ && last_ && fence_->GetCompletedValue() < last_) fence_->SetEventOnCompletion(last_, nullptr);
}

FrameRing::Slot* FrameRing::Free() {
    const auto done = fence_->GetCompletedValue();
    if (done == UINT64_MAX) return nullptr;
    // A slot may wait long for its next picture. What it held for the card goes back as soon as the card is done.
    for (auto& slot : slots_) if (slot.submitted <= done) slot.held.clear();
    const auto find = [&]() -> Slot* {
        for (std::size_t i = 0; i < used_; ++i) {
            auto& slot = slots_[i];
            // The published pictures have a reference of their own, even between two reads.
            if (slot.picture.use_count() <= 1 && slot.submitted <= done) return &slot;
        }
        return nullptr;
    };
    auto* slot = find();
    // A picture that is skipped is one that nobody ever sees. The oldest is worth less.
    for (auto old = earlier_.rbegin(); !slot && old != earlier_.rend(); ++old) {
        old->store(nullptr);
        slot = find();
    }
    return slot;
}

// A reader that comes in between finds a picture in two places, but none in no place.
void FrameRing::Publish(const std::shared_ptr<RingPicture>& picture) {
    if (apart_) {
        for (std::size_t i = earlier_.size(); --i > 0;) earlier_[i].store(earlier_[i - 1].load());
        earlier_[0].store(newest_.load());
    }
    newest_.store(picture);
}

// A new texture when the game changed its picture's size or format. Readers keep the old one for as long as they need.
bool FrameRing::Fit(Slot& slot, const D3D12_RESOURCE_DESC& buffer) {
    const auto format = CopyFormat(buffer.Format);
    if (slot.picture) {
        const auto had = slot.picture->texture->GetDesc();
        if (had.Width == buffer.Width && had.Height == buffer.Height && had.Format == format) return true;
    }
    D3D12_RESOURCE_DESC texture{};
    texture.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture.Width = buffer.Width;
    texture.Height = buffer.Height;
    texture.DepthOrArraySize = texture.MipLevels = 1;
    texture.Format = format;
    texture.SampleDesc.Count = 1;
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    auto picture = std::make_shared<RingPicture>();
    if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                IID_PPV_ARGS(&picture->texture)))) return false;
    KeepOnCard(picture->texture.Get());
    picture->width = static_cast<UINT>(buffer.Width);
    picture->height = buffer.Height;
    slot.picture = std::move(picture);
    return true;
}

bool FrameRing::Push(ID3D12Resource* buffer, DXGI_COLOR_SPACE_TYPE color, std::uint64_t id, std::int64_t qpc, bool flat,
                     core::PictureHead head, PublicationTime* observed, const Fill& fill, bool screen_halves) {
    const std::unique_lock lock(writer_, std::try_to_lock);
    const auto desc = buffer ? buffer->GetDesc() : D3D12_RESOURCE_DESC{};
    Slot* slot = lock && desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc.SampleDesc.Count == 1 &&
                         desc.DepthOrArraySize == 1 && desc.MipLevels == 1 ? Free() : nullptr;
    if (!slot || !Fit(*slot, desc) || FAILED(slot->allocator->Reset()) || FAILED(slot->list->Reset(slot->allocator.Get(), nullptr))) {
        ++skipped_;
        return false;
    }
    Change(slot->list.Get(), buffer, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    bool filled = true;
    if (fill) filled = fill(slot->list.Get(), buffer, slot->picture->texture.Get(), slot->held);
    else slot->list->CopyResource(slot->picture->texture.Get(), buffer);
    Change(slot->list.Get(), buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_PRESENT);
    if (FAILED(slot->list->Close()) || !filled) {
        ++skipped_;
        return false;
    }
    if (const auto done = fence_->GetCompletedValue(); done <= last_) behind_ = static_cast<unsigned>(last_ - done);
    ID3D12CommandList* lists[]{slot->list.Get()};
    queue_->ExecuteCommandLists(1, lists);
    slot->submitted = ++last_;
    if (FAILED(queue_->Signal(fence_.Get(), last_))) return false;  // the device is gone, and no slot is ever free again
    auto& picture = *slot->picture;
    picture.color = color;
    picture.id = id;
    picture.publication = pushed_.load(std::memory_order_relaxed) + 1;
    picture.qpc = qpc;
    picture.flat = flat;
    picture.halves = !flat || screen_halves;
    picture.head = head;
    picture.copied = last_;
    if (observed) {
        LARGE_INTEGER before{}, after{};
        QueryPerformanceCounter(&before);
        Publish(slot->picture);
        QueryPerformanceCounter(&after);
        *observed = {picture.publication, before.QuadPart, after.QuadPart};
    } else {
        Publish(slot->picture);
    }
    ++pushed_;
    return true;
}

bool FrameRing::Finished(const RingPicture& picture) const {
    const auto done = fence_->GetCompletedValue();
    return done != UINT64_MAX && done >= picture.copied;
}

std::shared_ptr<const RingPicture> FrameRing::Newest() const {
    return newest_.load();
}

std::array<std::shared_ptr<const RingPicture>, FrameRing::kRecent> FrameRing::After(std::uint64_t publication) const {
    std::array<std::shared_ptr<const RingPicture>, kRecent> found;
    std::size_t at = kRecent;
    std::uint64_t before = UINT64_MAX;
    const auto take = [&](std::shared_ptr<const RingPicture> picture) {
        if (!picture || picture->publication <= publication || picture->publication >= before) return;
        before = picture->publication;
        found[--at] = std::move(picture);
    };
    // The newest first: while the writer moves them on, nothing that was there is passed over.
    take(newest_.load());
    if (at < kRecent && before > publication + 1)
        for (const auto& earlier : earlier_) take(earlier.load());
    return found;
}

}  // namespace render
