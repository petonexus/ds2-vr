#include "decima/ui_picture.h"

#include <windows.h>

#include <atomic>
#include <cstring>

#include "decima/memory.h"

namespace decima {
namespace {

constexpr std::uint32_t kRgba8 = 12, kSampled = 0x89;                // EPixelFormat, and the use that both makers give
constexpr std::size_t kTextureBytes = 0x70, kUiTextureBytes = 0x38;  // from the records of the two types

void* Kept(std::size_t bytes) { return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, bytes); }

// The game's makers leave the name of an object at zero. Three pictures without a name came out as the first of them in one prompt
// (trial promptart, 2026-12-25). The memory is never given back, so its place is a name that no other object of ours gets.
void Name(void* object) {
    const std::uint64_t name[2]{reinterpret_cast<std::uint64_t>(object), 0x7276'3273'6469'7563};
    std::memcpy(static_cast<std::uint8_t*>(object) + kObjectName, name, sizeof(name));
}

}  // namespace

const void* UiPictures::Make(const std::uint8_t* pixels, std::uint32_t size) const {
    if (!ready() || !pixels || !size) return nullptr;
    void* card = nullptr;
    const Size wanted{size, size, kRgba8};
    make_(nullptr, &card, &wanted, 0, kSampled, 1, 0, 0, 1);
    if (!card) return nullptr;
    copy_(card, nullptr, pixels, size * 4, kRgba8);
    void* texture = Kept(kTextureBytes);
    void* picture = Kept(kUiTextureBytes);
    if (!texture || !picture) return nullptr;
    constexpr std::uint32_t kNoPadding[2]{};
    texture_(nullptr, texture);
    Name(texture);
    fill_(texture, card, kNoPadding);
    ui_(picture, texture);
    Name(picture);
    const auto at = reinterpret_cast<std::uintptr_t>(picture);
    std::uint32_t width = 0, height = 0;
    if (!ReadMemory(at + kUiTextureWidth, width) || !ReadMemory(at + kUiTextureHeight, height) || width != size || height != size)
        return nullptr;
    // One user that never goes, so that the game never frees what is not from its own heap.
    std::atomic_ref(*reinterpret_cast<std::int32_t*>(at + kUiTextureUsers)).fetch_add(1);
    return picture;
}

}  // namespace decima
