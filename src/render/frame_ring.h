// The game's latest pictures, copied on the queue that shows them, for a headset that runs at its own pace.
#pragma once

#include <d3d12.h>
#include <dxgicommon.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core/frame_heads.h"

namespace render {

struct RingPicture {
    Microsoft::WRL::ComPtr<ID3D12Resource> texture;  // in COPY_DEST whenever the queue is between two lists
    DXGI_COLOR_SPACE_TYPE color = DXGI_COLOR_SPACE_CUSTOM;
    UINT width = 0, height = 0;
    std::uint64_t id = 0;
    std::uint64_t publication = 0;  // successful copies in this ring, including flat screens
    std::int64_t qpc = 0;
    bool flat = true;  // for the screen that stands in the room, and not for the eyes
    bool halves = false;  // side by side, a picture for each eye: always so for the eyes, and on the screen when both see it in depth
    core::PictureHead head;  // remains paired with this picture, even if another arrives before the next read
    UINT64 copied = 0;  // for Finished
};

struct PublicationTime {
    std::uint64_t ordinal = 0;
    std::int64_t before = 0, after = 0;
};

class FrameRing {
public:
    // `apart`: the reader has a queue of its own. It asks Finished before it reads a picture, and holds it until its own work
    // is done. It keeps more of them at once.
    static std::unique_ptr<FrameRing> Create(ID3D12Device* device, ID3D12CommandQueue* queue, std::string& error, bool apart = false);
    ~FrameRing();  // waits for its copies
    FrameRing(const FrameRing&) = delete;
    FrameRing& operator=(const FrameRing&) = delete;

    // On the thread that shows the picture, before it is shown. Never waits: false skips it. Unless the reader is `apart`, it
    // must submit to the same queue, so the order of the lists keeps a copy from changing under it.
    // `fill`: records what takes the place of the plain copy, from the buffer in COPY_SOURCE to the picture in COPY_DEST, and gives what
    // must stay until the card is done. False: this picture is skipped, and then it recorded nothing.
    // `screen_halves`: a flat picture that holds one for each eye.
    using Held = std::vector<std::shared_ptr<const void>>;
    using Fill = std::function<bool(ID3D12GraphicsCommandList* list, ID3D12Resource* buffer, ID3D12Resource* picture, Held& held)>;
    bool Push(ID3D12Resource* buffer, DXGI_COLOR_SPACE_TYPE color, std::uint64_t id, std::int64_t qpc, bool flat,
              core::PictureHead head = {}, PublicationTime* observed = nullptr, const Fill& fill = {}, bool screen_halves = false);
    // The latest one, or null. It stays as it is for as long as it is held.
    std::shared_ptr<const RingPicture> Newest() const;
    // Those that came after that publication, the oldest first and null where there is none. Only a ring that is `apart` still has the
    // two before the newest: a reader that stood still for a while then finds pictures that lead on from the last one it saw.
    static constexpr std::size_t kRecent = 3;
    std::array<std::shared_ptr<const RingPicture>, kRecent> After(std::uint64_t publication) const;

    // The card has copied it, with everything the game had asked for before it.
    bool Finished(const RingPicture& picture) const;
    std::uint64_t pushed() const { return pushed_; }
    std::uint64_t skipped() const { return skipped_; }
    unsigned behind() const { return behind_; }  // earlier copies the card had not finished when the last picture came

private:
    struct Slot {
        std::shared_ptr<RingPicture> picture;
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
        UINT64 submitted = 0;
        Held held;
    };
    FrameRing() = default;
    Slot* Free();
    bool Fit(Slot& slot, const D3D12_RESOURCE_DESC& buffer);
    void Publish(const std::shared_ptr<RingPicture>& picture);

    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    // The latest, the one the headset reads, the one it read before that and the one being written. Apart: also two that the
    // card has not finished, and one that the headset's own work still reads. Those that `earlier_` alone holds go first when there is
    // no other place. A texture is made at its first use.
    std::array<Slot, 7> slots_;
    std::size_t used_ = 4;
    std::mutex writer_;  // only competing Push calls, never the reader
    std::atomic<std::shared_ptr<const RingPicture>> newest_;
    std::array<std::atomic<std::shared_ptr<const RingPicture>>, kRecent - 1> earlier_;  // the later one first, empty unless `apart`
    bool apart_ = false;
    UINT64 last_ = 0;
    std::atomic<std::uint64_t> pushed_ = 0, skipped_ = 0;
    std::atomic<unsigned> behind_ = 0;
};

}  // namespace render
