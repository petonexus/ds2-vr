#include "decima/last_bloom.h"

#include <windows.h>

#include <cmath>
#include <cstring>
#include <utility>

namespace decima::bloom {
namespace {
constexpr std::size_t kRect = 0x200, kLensLeft = 0x70, kLensRight = 0x74;                                       // of a record. Its frame is at 0
constexpr std::size_t kWidth = 0x9D0, kHeight = 0x9D4, kBlocks = 0x3F0, kRangeName = 0x7B8, kWayName = 0x7C8;  // of the pass

bool Read(const void* from, auto& value) noexcept {
    __try {
        std::memcpy(&value, from, sizeof value);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}
}  // namespace

SetNumbers* NumbersOf(const void* lay) noexcept {
    std::array<unsigned char, 10> code;
    if (!lay || !Read(static_cast<const std::byte*>(lay) + kSetNumbersCall - 5, code) || std::memcmp(code.data(), kBeforeNumbers.data(), kBeforeNumbers.size()))
        return nullptr;
    std::int32_t way;
    std::memcpy(&way, code.data() + 6, sizeof way);
    return reinterpret_cast<SetNumbers*>(reinterpret_cast<std::uintptr_t>(lay) + kSetNumbersCall + 5 + static_cast<std::intptr_t>(way));
}

Found Memory::Look(const void* pass, const void* target, const void* record, Place& place) noexcept {
    Laid now{};
    std::array<std::int32_t, 2> size;  // of the bloom's own picture, half as large
    const auto* view = static_cast<const std::byte*>(record);
    const auto* numbers = static_cast<const std::byte*>(pass);
    if (!pass || !target || !record || !Read(view, now.frame) || !Read(view + kRect, now.part) || !Read(view + kLensLeft, now.left) || !Read(view + kLensRight, now.right) ||
        !Read(numbers + kWidth, now.width) || !Read(numbers + kHeight, now.height) || !Read(target, size)) return Found::Nowhere;
    const auto& [x, y, to, bottom] = now.part;
    if (x < 0 || y != 0 || to - x < 32 || bottom < 16 || !(now.right > now.left) || !(now.width >= static_cast<float>(to)) ||
        !(now.height >= static_cast<float>(bottom)) || size[0] < 16 || size[1] < 8) return Found::Nowhere;
    const std::lock_guard guard(lock_);
    const auto close = [&](float a, float b) { return std::abs(a - b) < 1e-4f * (now.right - now.left); };
    const Laid* last = nullptr;
    bool own = false;
    for (const auto& one : laid_) {
        if (one.frame + 1 != now.frame || one.width != now.width || one.height != now.height) continue;
        // An eye's lens ends on the right where it ended, drawn alone or beside the other one.
        if (!last || close(one.right, now.right)) last = &one;
        own |= close(one.right, now.right) && close(one.left, now.left);
    }
    const auto then = last ? *last : Laid{};
    laid_[next_++ % laid_.size()] = now;
    if (own) return Found::InPlace;
    if (!last) return Found::Nowhere;
    // Each picture goes evenly over the tangents from its left edge to the right end of the part, also that of the eye that is drawn beside the other.
    const float a_tangent = static_cast<float>(then.part[2]) / ((then.right - then.left) * then.width);
    const float texel_x = 1 / static_cast<float>(size[0]), texel_y = 1 / static_cast<float>(size[1]);
    place.way = {(now.right - now.left) * now.width / static_cast<float>(to) * a_tangent, static_cast<float>(then.part[3]) / static_cast<float>(bottom), (now.left - then.left) * a_tangent, 0};
    place.range = {static_cast<float>(then.part[0]) / then.width + texel_x, texel_y, static_cast<float>(then.part[2]) / then.width - texel_x, static_cast<float>(then.part[3]) / then.height - texel_y};
    return Found::Told;
}

void Memory::Reset() noexcept {
    const std::lock_guard guard(lock_);
    laid_ = {};
}

bool Tell(SetNumbers* set, const void* pass, const Place& place) noexcept {
    const auto* numbers = static_cast<const std::byte*>(pass);
    const std::byte *blocks = nullptr, *first = nullptr;
    std::uint64_t range = 0, way = 0;
    if (!set || !pass || !Read(numbers + kBlocks, blocks) || !Read(numbers + kRangeName, range) || !Read(numbers + kWayName, way) || !range || !way ||
        !blocks || !Read(blocks, first) || !first) return false;
    for (const auto& [name, four] : {std::pair{range, &place.range}, std::pair{way, &place.way}}) {
        const void* const where[] = {blocks + (1 + (name >> 8 & 3)) * sizeof(void*), first + 0x70};
        set(where, name, 4, four->data());
    }
    return true;
}

}  // namespace decima::bloom
