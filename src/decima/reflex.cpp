#include "decima/reflex.h"

#include <cstddef>
#include <cstring>

#include "decima/memory.h"

namespace decima::reflex {

std::optional<Options> GamesOwn(const void* load) noexcept {
    if (!load) return {};
    const auto* bytes = static_cast<const std::byte*>(load);
    std::int32_t displacement;
    std::memcpy(&displacement, bytes + 12, sizeof displacement);
    std::uintptr_t modes = 0, part = 0;
    Options options;
    if (!ReadMemory(reinterpret_cast<std::uintptr_t>(bytes) + 16 + displacement, modes) || !modes || !ReadMemory(modes + 0x10, part) || !part ||
        !ReadMemory(part + 8, options)) return {};
    if (!IsEqualGUID(options.type, Options{}.type) || options.version != 1 || options.mode > kBoost) return {};
    options.next = nullptr;
    return options;
}

}  // namespace decima::reflex
