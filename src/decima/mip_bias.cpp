#include "decima/mip_bias.h"

#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "decima/memory.h"

namespace decima::mip {
namespace {

// The global that an eight-byte load reads, its 32-bit displacement in the last four.
const std::byte* Target(const std::byte* load) noexcept {
    std::int32_t displacement;
    std::memcpy(&displacement, load + 4, sizeof displacement);
    return load + 8 + displacement;
}

bool Write(float* to, float value) noexcept {
    __try {
        *to = value;
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

}  // namespace

std::optional<Biases> BiasesOf(const void* read) noexcept {
    if (!read) return std::nullopt;
    const auto* bytes = static_cast<const std::byte*>(read);
    return Biases{reinterpret_cast<const float*>(Target(bytes)), reinterpret_cast<float*>(const_cast<std::byte*>(Target(bytes + 8)))};
}

float WantedExtra(bool pair, float game) noexcept { return pair && game < kDlssAtMost ? kDlssExtra : 0.0f; }

std::optional<Values> Read(const Biases& biases) noexcept {
    Values values{};
    if (!biases.game || !biases.extra || !ReadMemory(reinterpret_cast<std::uintptr_t>(biases.game), values.game) ||
        !ReadMemory(reinterpret_cast<std::uintptr_t>(biases.extra), values.extra)) return std::nullopt;
    return values;
}

std::optional<float> Hold(const Biases& biases, bool pair) noexcept {
    const auto now = Read(biases);
    if (!now) return std::nullopt;
    const float wanted = WantedExtra(pair, now->game);
    if (now->extra == wanted) return now->extra;
    return Write(biases.extra, wanted) ? std::optional(wanted) : std::nullopt;
}

}  // namespace decima::mip
