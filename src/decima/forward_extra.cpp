#include "decima/forward_extra.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>

#include "decima/memory.h"

namespace decima {
namespace {

// Of an item: the tag, whose address (without its four low bits) is the descriptor that the item's material shares. An item is
// 0x30 bytes. Of the descriptor: the mask of techniques.
constexpr std::uintptr_t kItemSize = 0x30, kItemTag = 0x08, kTechniques = 0x58;
constexpr std::uint64_t kTagFlags = 0xF;
// Of the view's record: its number. Of the renderer: the width and height of the extra target, the sixth of its target sets.
constexpr std::uintptr_t kViewNumber = 0x89C, kExtraWidth = 0x2D8, kExtraHeight = 0x2DC;
// The bits of the mask that the loop tests, in that order.
constexpr unsigned kHalfBit = 27, kQuarterBit = 30, kExtraBit = 29;

// Items are read a few at a time, so that no one of them is a call of its own and the stack stays small.
constexpr std::uint32_t kChunk = 64;

bool Has(std::uint64_t mask, unsigned bit) noexcept { return (mask >> bit) & 1; }

}  // namespace

Technique TechniqueOf(std::uint64_t mask) noexcept {
    if (Has(mask, kHalfBit)) return Technique::Half;
    if (Has(mask, kQuarterBit)) return Technique::Quarter;
    if (Has(mask, kExtraBit)) return Technique::Extra;
    return Technique::None;
}

ExtraForwardDraw ReadExtraForwardDraw(const void* renderer, const void* view, const void* items, std::int32_t count) noexcept {
    ExtraForwardDraw draw;
    const auto renderer_at = reinterpret_cast<std::uintptr_t>(renderer);
    const auto view_at = reinterpret_cast<std::uintptr_t>(view);
    if (view_at) ReadMemory(view_at + kViewNumber, draw.view);  // each stays as it is, -1 or 0, when it cannot be read
    if (renderer_at) {
        ReadMemory(renderer_at + kExtraWidth, draw.width);
        ReadMemory(renderer_at + kExtraHeight, draw.height);
    }
    if (count < 1) return draw;
    draw.items = static_cast<std::uint32_t>(count);

    const auto list = reinterpret_cast<std::uintptr_t>(items);
    const std::uint32_t wanted = std::min(draw.items, kMaxItems);
    std::uint32_t done = 0;
    std::uintptr_t descriptor = 0;  // the last one read: items that share a material are next to each other
    Technique technique = Technique::None;
    while (done < wanted) {
        const std::uint32_t n = std::min(kChunk, wanted - done);
        std::array<std::byte, kChunk * kItemSize> bytes;
        if (!list || !ReadMemory(list + done * kItemSize, bytes.data(), n * kItemSize)) break;  // the rest cannot be told
        for (std::uint32_t i = 0; i < n; ++i) {
            std::uint64_t tag;
            std::memcpy(&tag, bytes.data() + i * kItemSize + kItemTag, sizeof tag);
            const auto at = static_cast<std::uintptr_t>(tag & ~kTagFlags);
            if (!descriptor || at != descriptor) {
                std::uint64_t mask;
                if (!at || !ReadMemory(at + kTechniques, mask)) {
                    ++draw.unread;
                    descriptor = 0;
                    continue;
                }
                descriptor = at;
                technique = TechniqueOf(mask);
            }
            switch (technique) {
                case Technique::Half: ++draw.half; break;
                case Technique::Quarter: ++draw.quarter; break;
                case Technique::Extra: ++draw.extra; break;
                case Technique::None: break;
            }
        }
        done += n;
    }
    draw.unread += draw.items - done;  // those past the limit, and those of a chunk that could not be read
    return draw;
}

}  // namespace decima
