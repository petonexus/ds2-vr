// Small copies of one box of the game's texture, made on the queue that uses it, for a headset that reads them later.
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "core/frame_heads.h"
#include "core/subtitles.h"

namespace render {

struct RegionPicture {
    Microsoft::WRL::ComPtr<ID3D12Resource> texture;  // in COPY_DEST whenever the queue is between two lists
    UINT width = 0, height = 0;  // of the box, at the texture's top left
    UINT texture_width = 0, texture_height = 0;
    std::uint64_t id = 0;  // the number of the push that filled it, from 1
    unsigned tag = 0;  // the source region requested by the reader, published with its matching picture
    core::PictureHead head;  // of the frame that the interface was drawn over
    UINT64 copied = 0;  // for Finished
};

// What the box held when it was last read back, a tenth of a second ago or so. Unknown until then, and for a format that
// is not read: only 8 bits in four channels, alpha last.
enum class Holds { Unknown, Nothing, Text };
// Inspect keeps every picture. Subtitles need only periodic samples when blank. Prompts keep sampled picture and box together.
// Wrist is requested only while raised or at the ear. The first image can be shown immediately. Later samples identify empty
// parts. Its box changes often, so its textures have the source's size and any box fits in them.
enum class RegionUse { Inspect, Subtitles, Prompt, Wrist };

struct RegionNewest {
    std::shared_ptr<const RegionPicture> picture;  // null before the first push
    Holds holds = Holds::Unknown;
    core::PixelRect box;  // the part of the picture that holds what is lit in it, for a ring that is asked for one; empty otherwise
    std::uint64_t crop_content = 0;  // the same ID only for byte-identical sampled pixels in the box
    bool detached = false;  // scene labels beyond the strip, sampled at the same time as the icon
};

class RegionRing {
public:
    static std::unique_ptr<RegionRing> Create(ID3D12Device* device, ID3D12CommandQueue* queue, std::string& error,
                                              RegionUse use = RegionUse::Inspect);
    ~RegionRing();  // waits for its copies
    RegionRing(const RegionRing&) = delete;
    RegionRing& operator=(const RegionRing&) = delete;

    // On the thread that uses `source`, which is in `state` at that moment and is left in it. Never waits: false skips it.
    // What reads a picture must submit to the same queue, so the order of the lists keeps a copy from changing under a reader.
    // For scene prompts, inspect_sides allows the next scheduled readback to include both ends of a row with a central icon.
    bool Push(ID3D12Resource* source, D3D12_RESOURCE_STATES state, const core::PixelRect& box, bool subtitle_hidden = false,
              unsigned tag = 0, const core::PictureHead& head = {}, bool inspect_sides = false);
    // On the producing thread, collect a completed verdict between scheduled copies. Never submit or wait.
    void Poll();
    // The latest one, or this reader's previous snapshot while a copy is being prepared. Held pictures never change.
    RegionNewest Newest(const RegionNewest& previous = {}) const;
    // The card has copied it. A reader on another queue asks before it reads, and holds the picture until its own work is done.
    bool Finished(const RegionPicture& picture) const;

    std::uint64_t pushed() const { return pushed_; }
    std::uint64_t skipped() const { return skipped_; }
    std::uint64_t reads() const { return reads_; }  // copies made for the verdict

private:
    // What a verdict is about: when either changes, the old one says nothing.
    struct Shape {
        core::PixelRect box;
        DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        UINT scene_width = 0;
        bool operator==(const Shape&) const = default;
    };
    struct Slot {
        std::shared_ptr<RegionPicture> picture;
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list;
        UINT64 submitted = 0;
    };
    // The one copy of a slot that waits for the CPU. Only one at a time.
    struct Readback {
        std::shared_ptr<const RegionPicture> picture;  // prompt and inspection pixels stay with their own crop
        Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        UINT64 bytes = 0, capacity = 0;
        Shape shape;
        UINT64 submitted = 0;  // 0 when nothing waits
    };
    RegionRing() = default;
    Slot* Free();
    bool Fit(Slot& slot, const Shape& shape, UINT width, UINT height);
    bool Prepare(const Shape& shape);
    void Collect();
    void RememberCrop(const std::uint8_t* pixels, std::uint32_t pitch);

    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue_;
    Microsoft::WRL::ComPtr<ID3D12Fence> fence_;
    // The latest, the one the headset reads, the one it read before that and the one being written.
    std::array<Slot, 4> slots_;
    mutable std::mutex lock_;
    Slot* newest_ = nullptr;
    UINT64 last_ = 0;
    Shape shape_;
    Holds holds_ = Holds::Unknown;
    bool probe_only_ = false;  // the most recent subtitle sample has no matching display texture
    bool inspect_sides_ = false, detached_ = false;
    core::PixelRect box_;
    std::shared_ptr<const RegionPicture> boxed_;
    core::PixelRect content_box_;
    std::unique_ptr<std::uint8_t[]> crop_bytes_;
    std::uint64_t crop_content_ = 0;
    RegionUse use_ = RegionUse::Inspect;
    Readback readback_;
    std::chrono::steady_clock::time_point next_read_{};
    std::atomic<std::uint64_t> pushed_ = 0, skipped_ = 0, reads_ = 0;
};

}  // namespace render
