#include "render/region_ring.h"

#include <cstring>
#include <new>
#include <utility>

#include "core/wrist.h"
#include "render/hud_scan.h"
#include "render/present_copy.h"

namespace render {
namespace {

using Clock = std::chrono::steady_clock;
constexpr auto kReadEvery = std::chrono::milliseconds(100);
constexpr std::size_t kCropCacheBytes = 256 * 1024;

void Change(ID3D12GraphicsCommandList* list, ID3D12Resource* resource, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to) {
    if (from == to) return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
    list->ResourceBarrier(1, &barrier);
}

// 8 bits in each of four channels, alpha last: what render::HoldsText reads.
bool ReadsAlpha(DXGI_FORMAT copy_format) {
    return copy_format == DXGI_FORMAT_R8G8B8A8_TYPELESS || copy_format == DXGI_FORMAT_B8G8R8A8_TYPELESS;
}

D3D12_RESOURCE_DESC TextureOf(UINT width, UINT height, DXGI_FORMAT format) {
    D3D12_RESOURCE_DESC texture{};
    texture.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture.Width = width;
    texture.Height = height;
    texture.DepthOrArraySize = texture.MipLevels = 1;
    texture.Format = format;
    texture.SampleDesc.Count = 1;
    return texture;
}

}  // namespace

std::unique_ptr<RegionRing> RegionRing::Create(ID3D12Device* device, ID3D12CommandQueue* queue, std::string& error,
                                               RegionUse use) {
    std::unique_ptr<RegionRing> ring(new RegionRing);
    ring->use_ = use;
    ring->device_ = device;
    ring->queue_ = queue;
    bool made = device && queue && queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT &&
                SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&ring->fence_)));
    for (auto& slot : ring->slots_) {
        made = made && SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&slot.allocator))) &&
               SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot.allocator.Get(), nullptr,
                                                   IID_PPV_ARGS(&slot.list))) && SUCCEEDED(slot.list->Close());
    }
    if (made) {
        if (use == RegionUse::Prompt || use == RegionUse::Subtitles)
            ring->crop_bytes_.reset(new (std::nothrow) std::uint8_t[kCropCacheBytes]);
        return ring;
    }
    error = "the graphics card gives nothing to copy the game's subtitles with";
    return nullptr;
}

RegionRing::~RegionRing() {
    if (fence_ && last_ && fence_->GetCompletedValue() < last_) fence_->SetEventOnCompletion(last_, nullptr);
}

RegionRing::Slot* RegionRing::Free() {
    const auto done = fence_->GetCompletedValue();
    if (done == UINT64_MAX) return nullptr;
    for (auto& slot : slots_) {
        if (&slot != newest_ && slot.picture.use_count() <= 1 && slot.submitted <= done) return &slot;
    }
    return nullptr;
}

// A new texture when its size or its format changed. Readers keep the old one for as long as they need.
bool RegionRing::Fit(Slot& slot, const Shape& shape, UINT width, UINT height) {
    if (slot.picture) {
        const auto had = slot.picture->texture->GetDesc();
        if (had.Width == width && had.Height == height && had.Format == shape.format) return true;
    }
    const auto texture = TextureOf(width, height, shape.format);
    const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    auto picture = std::make_shared<RegionPicture>();
    if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                IID_PPV_ARGS(&picture->texture)))) return false;
    picture->texture_width = width;
    picture->texture_height = height;
    slot.picture = std::move(picture);
    return true;
}

// The buffer that the next verdict is copied into. Never called while one is on its way.
bool RegionRing::Prepare(const Shape& shape) {
    // A possible D-pad warrants a wider look at the next sample. The display texture never changes for this.
    const auto texture = TextureOf(inspect_sides_ ? shape.scene_width : shape.box.width, shape.box.height, shape.format);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};  // its row pitch is aligned to 256
    UINT64 bytes = 0;
    device_->GetCopyableFootprints(&texture, 0, 1, 0, &layout, nullptr, nullptr, &bytes);
    if (!readback_.buffer || readback_.capacity < bytes) {
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = bytes;
        buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
        buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                    IID_PPV_ARGS(&readback_.buffer)))) {
            readback_.capacity = 0;
            return false;
        }
        readback_.capacity = bytes;
    }
    readback_.bytes = bytes;
    readback_.layout = layout;
    return true;
}

void RegionRing::Poll() {
    const std::unique_lock lock(lock_, std::try_to_lock);
    if (lock) Collect();
}

void RegionRing::RememberCrop(const std::uint8_t* pixels, std::uint32_t pitch) {
    const auto stride = std::size_t{box_.width} * 4;
    const auto bytes = stride * box_.height;
    if (!crop_bytes_ || !boxed_ || !bytes || bytes > kCropCacheBytes) {
        crop_content_ = 0;
        return;
    }
    const auto row = [&](std::uint32_t y) { return pixels + (std::size_t{box_.top} + y) * pitch + std::size_t{box_.left} * 4; };
    std::uint32_t y = 0;
    if (crop_content_ && box_ == content_box_) {
        for (; y < box_.height && std::memcmp(row(y), crop_bytes_.get() + y * stride, stride) == 0; ++y) {}
        if (y == box_.height) return;
    }
    for (; y < box_.height; ++y) {
        std::memcpy(crop_bytes_.get() + y * stride, row(y), stride);
    }
    content_box_ = box_;
    crop_content_ = boxed_->id;
}

// Takes the verdict of the copy that has finished, if it is still about the box that is pushed.
void RegionRing::Collect() {
    if (!readback_.submitted) return;
    const auto done = fence_->GetCompletedValue();
    if (done == UINT64_MAX || done < readback_.submitted) return;
    readback_.submitted = 0;
    auto sampled = std::move(readback_.picture);
    void* pixels = nullptr;
    const D3D12_RANGE all{0, static_cast<SIZE_T>(readback_.bytes)}, nothing_written{};
    if (!(readback_.shape == shape_) || FAILED(readback_.buffer->Map(0, &all, &pixels))) return;
    const auto& footprint = readback_.layout.Footprint;
    const auto* first = static_cast<const std::uint8_t*>(pixels) + readback_.layout.Offset;
    bool text = false;
    if (use_ == RegionUse::Prompt) {
        const auto* rows = first;
        const auto& strip = shape_.box;
        if (footprint.Width > strip.width) first += 4 * strip.left;
        box_ = render::PromptBox(first, strip.width, footprint.Height, footprint.RowPitch, &text);
        // A blank strip, a side prompt or an action already reaching the edge needs no wider read.
        const auto left = strip.left + box_.left, centre = shape_.scene_width / 2;
        const bool candidate = box_.left && box_.left + box_.width < strip.width && left < centre &&
                               centre < left + box_.width && box_.height >= strip.height / 8;
        const auto marks = candidate ? ScanChoice(rows, footprint.Width, footprint.RowPitch, strip, shape_.scene_width) : ChoiceMarks{};
        inspect_sides_ = marks.button;
        detached_ = marks.detached;
        boxed_ = std::move(sampled);
    } else {
        const bool objective = use_ == RegionUse::Wrist && sampled &&
                               core::WristReader::TileOf(sampled->tag) == core::WristReader::kObjectives;
        text = objective ? render::WristObjectiveAreaVisible(first, footprint.Width, footprint.Height, footprint.RowPitch)
                         : render::HoldsText(first, footprint.Width, footprint.Height, footprint.RowPitch);
        if (use_ == RegionUse::Subtitles) {
            box_ = text ? render::LowerPromptBox(first, footprint.Width, footprint.Height, footprint.RowPitch) : core::PixelRect{};
            boxed_ = box_.width ? std::move(sampled) : nullptr;
            if (box_.width && !boxed_) {
                // A hidden-band probe had no colour copy. Ask for one paired read now and leave the old pixels dark.
                box_ = {};
                next_read_ = {};
                crop_content_ = 0;
                readback_.buffer->Unmap(0, &nothing_written);
                holds_ = Holds::Unknown;
                return;
            }
        } else if (sampled) boxed_ = std::move(sampled);
    }
    // RegionBlit reads just these texels with no filtering. The newest source still has its own ID and texture.
    if (use_ == RegionUse::Prompt || use_ == RegionUse::Subtitles) RememberCrop(first, footprint.RowPitch);
    holds_ = text ? Holds::Text : Holds::Nothing;
    readback_.buffer->Unmap(0, &nothing_written);
}

bool RegionRing::Push(ID3D12Resource* source, D3D12_RESOURCE_STATES state, const core::PixelRect& box,
                      bool subtitle_hidden, unsigned tag, const core::PictureHead& head, bool inspect_sides) {
    const std::unique_lock lock(lock_, std::try_to_lock);
    const auto desc = source ? source->GetDesc() : D3D12_RESOURCE_DESC{};
    const bool wanted = lock && box.width && box.height && desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D &&
                        desc.SampleDesc.Count == 1 && desc.DepthOrArraySize == 1 && desc.MipLevels == 1 &&
                        std::uint64_t{box.left} + box.width <= desc.Width && std::uint64_t{box.top} + box.height <= desc.Height;
    Slot* slot = nullptr;
    const Shape shape{box, CopyFormat(desc.Format), inspect_sides && use_ == RegionUse::Prompt ? static_cast<UINT>(desc.Width) : 0u};
    const auto now = Clock::now();
    if (wanted) {
        Collect();
        if (!(shape == shape_)) {  // what was said about another box says nothing about this one
            shape_ = shape;
            holds_ = Holds::Unknown;
            probe_only_ = false;
            inspect_sides_ = detached_ = false;
            box_ = {};
            boxed_.reset();
            crop_content_ = 0;
            next_read_ = {};
        }
        // The crop belongs to the sampled pixels, never to a later frame of a different prompt.
        const bool text_area = use_ == RegionUse::Subtitles || use_ == RegionUse::Wrist;
        const bool sampled = (text_area && holds_ == Holds::Nothing) || use_ == RegionUse::Prompt ||
                             (use_ == RegionUse::Subtitles && box_.width);
        if (sampled && (readback_.submitted || now < next_read_)) return true;
        slot = Free();
    }
    // A glance gets a picture immediately. While it lasts, test the alpha at the subtitle cadence to centre
    // a lone cargo or notice panel and stop copying a blank region on every present.
    // The whole interface is shown as it is, and is too big to read back.
    const bool inspect = core::WristReader::TileOf(tag) != core::WristReader::kWhole &&
                         (use_ != RegionUse::Wrist || newest_ != nullptr || tag);
    const bool read = slot && inspect && ReadsAlpha(shape.format) && !readback_.submitted && now >= next_read_ && Prepare(shape);
    const bool whole = use_ == RegionUse::Wrist;
    if (!slot || !Fit(*slot, shape, whole ? static_cast<UINT>(desc.Width) : box.width, whole ? desc.Height : box.height) ||
        FAILED(slot->allocator->Reset()) || FAILED(slot->list->Reset(slot->allocator.Get(), nullptr))) {
        ++skipped_;
        return false;
    }
    auto* list = slot->list.Get();
    auto* texture = slot->picture->texture.Get();
    D3D12_TEXTURE_COPY_LOCATION from{source, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}}, to{texture, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
    const D3D12_BOX region{box.left, box.top, 0, box.left + box.width, box.top + box.height, 1};
    Change(list, source, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    // Keep the regular readback and fence. An unlit, settled subtitle band only needs detection.
    const bool probe = read && subtitle_hidden && use_ == RegionUse::Subtitles && holds_ == Holds::Nothing && newest_;
    if (!probe) list->CopyTextureRegion(&to, 0, 0, 0, &from, &region);
    if (read) {
        D3D12_TEXTURE_COPY_LOCATION into{readback_.buffer.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
        into.PlacedFootprint = readback_.layout;
        auto sample = region;
        if (into.PlacedFootprint.Footprint.Width > box.width) {
            sample.left = 0;
            sample.right = shape.scene_width;
        }
        list->CopyTextureRegion(&into, 0, 0, 0, &from, &sample);
    }
    Change(list, source, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
    if (FAILED(list->Close())) {
        ++skipped_;
        return false;
    }
    ID3D12CommandList* lists[]{list};
    queue_->ExecuteCommandLists(1, lists);
    slot->submitted = ++last_;
    if (FAILED(queue_->Signal(fence_.Get(), last_))) return false;  // the device is gone, and no slot is ever free again
    if (read) {
        readback_.submitted = last_;
        readback_.shape = shape;
        if (use_ == RegionUse::Prompt || (use_ == RegionUse::Wrist && tag) || (use_ == RegionUse::Subtitles && !probe))
            readback_.picture = slot->picture;
        next_read_ = now + (boxed_ && box_.width ? std::chrono::milliseconds(40) : kReadEvery);
        ++reads_;
    }
    probe_only_ = probe;
    if (probe) return true;  // keep the previous picture and its dimensions until a real colour copy
    slot->picture->width = box.width;
    slot->picture->height = box.height;
    slot->picture->tag = tag;
    slot->picture->head = head;
    slot->picture->id = ++pushed_;
    slot->picture->copied = last_;
    newest_ = slot;
    return true;
}

RegionNewest RegionRing::Newest(const RegionNewest& previous) const {
    const std::unique_lock lock(lock_, std::try_to_lock);
    if (!lock) return previous;
    // A positive result normally gets fresh colour in the same Push. Do not relight stale pixels if that push failed.
    const auto holds = probe_only_ && holds_ == Holds::Text ? Holds::Unknown : holds_;
    return {boxed_ ? boxed_ : newest_ ? newest_->picture : nullptr, holds, box_, crop_content_, detached_};
}

bool RegionRing::Finished(const RegionPicture& picture) const {
    const auto done = fence_->GetCompletedValue();
    return done != UINT64_MAX && done >= picture.copied;
}

}  // namespace render
