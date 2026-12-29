#include "decima/mirror_surface.h"

#include <cstdint>

#include "decima/memory.h"

namespace decima::mirror {
namespace {

constexpr std::size_t kCall = 0x56;   // of the pick: E8, then how far the list's function is from the next instruction
constexpr std::size_t kCount = 0x10;  // of the list
constexpr std::int32_t kMost = 4096;

}  // namespace

List* ListOf(const void* pick) noexcept {
    const auto call = reinterpret_cast<std::uintptr_t>(pick) + kCall;
    std::uint8_t code = 0;
    std::int32_t away = 0;
    if (!pick || !ReadMemory(call, code) || code != 0xE8 || !ReadMemory(call + 1, away)) return nullptr;
    return reinterpret_cast<List*>(call + 5 + static_cast<std::intptr_t>(away));
}

int Count(const void* list) noexcept {
    std::int32_t count = 0;
    if (!list || !ReadMemory(reinterpret_cast<std::uintptr_t>(list) + kCount, count)) return 0;
    return count > 0 && count <= kMost ? count : 0;
}

}  // namespace decima::mirror
