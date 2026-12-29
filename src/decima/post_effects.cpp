#include "decima/post_effects.h"

#include <windows.h>

#include <intrin.h>

#include <cstring>

#include "decima/memory.h"

namespace decima::post {
namespace {

// Clears and sets bits of the mask in place, so a bit that the game writes meanwhile is never undone.
bool Change(std::uint32_t* mask, std::uint32_t clear, std::uint32_t set) noexcept {
    __try {
        auto* word = reinterpret_cast<volatile long*>(mask);
        if (clear) _InterlockedAnd(word, static_cast<long>(~clear));
        if (set) _InterlockedOr(word, static_cast<long>(set));
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

// Writes the flares byte in place, under the same guard as the mask.
bool ChangeFlares(std::uint8_t* flares, std::uint8_t wanted) noexcept {
    __try {
        _InterlockedExchange8(reinterpret_cast<volatile char*>(flares), static_cast<char>(wanted));
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

// Writes the dirt strength in place, under the same guard as the mask.
bool WriteStrength(void* bloom, float value) noexcept {
    __try {
        std::memcpy(static_cast<std::byte*>(bloom) + kDirtStrengthAt, &value, sizeof value);
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

// Writes the scale first: the flag is what makes the game read it.
bool WriteCurve(void* bloom, float scale) noexcept {
    __try {
        std::memcpy(static_cast<std::byte*>(bloom) + kCurveScaleAt, &scale, sizeof scale);
        static_cast<std::uint8_t*>(bloom)[kCurveWantedAt] = 1;
        return true;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

// The global that a load of `size` bytes reads, its 32-bit displacement in the last four.
const std::byte* Target(const void* load, std::size_t size) noexcept {
    const auto* bytes = static_cast<const std::byte*>(load);
    std::int32_t displacement;
    std::memcpy(&displacement, bytes + size - 4, sizeof displacement);
    return bytes + size + displacement;
}

}  // namespace

std::uint32_t OptionsMask(std::uint32_t mask, std::span<const std::byte> options) noexcept {
    if (options.size() != kOptionsBytes) return mask;
    float motion_blur = 0;
    std::memcpy(&motion_blur, options.data() + kMotionBlurOption, sizeof motion_blur);
    mask |= kAlwaysOn;
    mask = motion_blur > 0.01f ? mask | kMotionBlur : mask & ~kMotionBlur;
    return options[kVignetteOption] != std::byte{0} ? mask | kVignette : mask & ~kVignette;
}

std::optional<Sites> SitesOf(const void* mask_load, const void* service_load, const void* flares_store) noexcept {
    if (!mask_load || !service_load) return std::nullopt;
    std::uint8_t* flares = nullptr;
    if (flares_store) {
        const auto* store = static_cast<const std::byte*>(flares_store);
        flares = reinterpret_cast<std::uint8_t*>(const_cast<std::byte*>(Target(store + 7, 6)));
    }
    return Sites{reinterpret_cast<std::uint32_t*>(const_cast<std::byte*>(Target(mask_load, 6))),
                 reinterpret_cast<void* const*>(Target(service_load, 7)), flares};
}

std::optional<bool> VignetteOption(void* const* service) noexcept {
    std::uint8_t value = 0;
    const std::byte* options = OptionsInUse(service);
    if (!options || !ReadMemory(reinterpret_cast<std::uintptr_t>(options + kVignetteOption), value)) return std::nullopt;
    return value != 0;
}

std::optional<bool> MotionBlurOption(void* const* service) noexcept {
    float value = 0;
    const std::byte* options = OptionsInUse(service);
    if (!options || !ReadMemory(reinterpret_cast<std::uintptr_t>(options + kMotionBlurOption), value)) return std::nullopt;
    return value > 0.01f;
}

std::optional<std::uint8_t> FlaresOption(void* const* service) noexcept {
    std::uint8_t value = 0;
    const std::byte* options = OptionsInUse(service);
    if (!options || !ReadMemory(reinterpret_cast<std::uintptr_t>(options + kFlaresOption), value)) return std::nullopt;
    return value;
}

std::optional<std::uint32_t> ReadMask(const Sites& sites) noexcept {
    std::uint32_t mask = 0;
    if (!sites.mask || !ReadMemory(reinterpret_cast<std::uintptr_t>(sites.mask), mask)) return std::nullopt;
    return mask;
}

std::optional<std::uint8_t> ReadFlares(const Sites& sites) noexcept {
    std::uint8_t flares = 0;
    if (!sites.flares || !ReadMemory(reinterpret_cast<std::uintptr_t>(sites.flares), flares)) return std::nullopt;
    return flares;
}

const std::byte* OptionsInUse(void* const* service) noexcept {
    std::uintptr_t object = 0, table = 0, getter = 0;
    std::uint8_t code[sizeof kOptionsGetter];
    if (!service || !ReadMemory(reinterpret_cast<std::uintptr_t>(service), object) || !object || !ReadMemory(object, table) ||
        !table || !ReadMemory(table + kOptionsSlot * sizeof(void*), getter) || !getter || !ReadMemory(getter, code) ||
        std::memcmp(code, kOptionsGetter, sizeof code) != 0) return nullptr;
    return reinterpret_cast<const std::byte*>(object + kOptionsAt);
}

std::optional<std::uint32_t> Hold(const Sites& sites, bool pair, Flat& flat) noexcept {
    std::uint32_t wanted = 0;  // of the seven bits
    std::uint8_t wanted_flares = 0;
    if (!pair) {
        std::byte options[kOptionsBytes];
        const std::byte* in_use = OptionsInUse(sites.service);
        if (in_use && ReadMemory(reinterpret_cast<std::uintptr_t>(in_use), options)) {
            flat.bits = OptionsMask(0, options) & kOffInPair;
            flat.flares = static_cast<std::uint8_t>(options[kFlaresOption]);
        }
        wanted = flat.bits;
        wanted_flares = flat.flares;
    }
    const auto mask = ReadMask(sites);
    if (!mask) return std::nullopt;
    std::optional<std::uint8_t> flares_now;
    if (sites.flares) flares_now = ReadFlares(sites);  // unread, the flares are left alone and the mask is still held
    const std::uint32_t now = *mask & kOffInPair;
    std::uint32_t held = *mask;
    if (now != wanted) {
        if (!Change(sites.mask, now & ~wanted, wanted & ~now)) return std::nullopt;
        held = (*mask & ~kOffInPair) | wanted;
    }
    if (flares_now && *flares_now != wanted_flares && !ChangeFlares(sites.flares, wanted_flares)) return std::nullopt;
    return held;
}

bool SoftenBloom(void* bloom, float share) noexcept {
    const auto at = reinterpret_cast<std::uintptr_t>(bloom);
    float scale = 0;
    std::uint8_t wanted = 0;
    return bloom && share >= 0 && share <= 1 && ReadMemory(at + kCurveScaleAt, scale) && scale == 1.0f &&
           ReadMemory(at + kCurveWantedAt, wanted) && wanted <= 1 && WriteCurve(bloom, share);
}

NoDirt::NoDirt(void* bloom) noexcept : bloom_(bloom) {
    if (!bloom_) return;
    float value = 0;
    std::uintptr_t texture = 0;
    if (!ReadMemory(reinterpret_cast<std::uintptr_t>(bloom_) + kDirtStrengthAt, value) || !(value > 0.0f) ||
        !ReadMemory(reinterpret_cast<std::uintptr_t>(bloom_) + kDirtTextureAt, texture) || !texture) return;
    if (WriteStrength(bloom_, 0.0f)) {
        strength_ = value;
        held_ = true;
    }
}

NoDirt::~NoDirt() {
    if (held_) WriteStrength(bloom_, strength_);
}

}  // namespace decima::post
