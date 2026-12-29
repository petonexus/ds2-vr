#include "decima/gun_bolt.h"

#include <cstddef>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

constexpr std::size_t kParameters = 0x2180, kReadySound = 0x288, kEmptySound = 0x298;
constexpr std::size_t kModel = 0x1DA0, kVariables = 0x1E28, kMode = 0x21CC, kModelVariables = 0x58;
constexpr std::size_t kVariableSize = 0x40, kVariableType = 0xD;
constexpr std::uint32_t kSlideVariable = 7, kSlideValue = 17;  // of the first mode of a gun; the second has the next of each

Address Pointer(Address at) noexcept {
    Address value = 0;
    return ReadMemory(at, value) ? value : 0;
}

void Play(Address weapon, std::size_t sound, const BoltCalls& calls) {
    const auto parameters = Pointer(weapon + kParameters);
    const auto resource = parameters ? Pointer(parameters + sound) : 0;
    constexpr std::array<std::uint64_t, 2> kNoJoint{};
    if (resource) calls.sound(reinterpret_cast<void*>(weapon), reinterpret_cast<const void*>(resource), kNoJoint.data());
}

}  // namespace

std::optional<BoltCalls> ResolveBoltCalls(void* (*find)(void*, const Signature&), void* context) noexcept {
    BoltCalls calls{reinterpret_cast<PlayWeaponSound*>(find(context, kPlayWeaponSound)), nullptr};
    const auto site = reinterpret_cast<Address>(find(context, kSlideCall));
    std::int32_t distance = 0;
    auto start = kPulseStart;
    if (!calls.sound || !site || !ReadMemory(site + 1, distance)) return {};
    const Address pulse = site + 5 + static_cast<std::intptr_t>(distance);
    if (!ReadMemory(pulse, start) || start != kPulseStart) return {};
    calls.pulse = reinterpret_cast<PulseModelVariable*>(pulse);
    return calls;
}

void ClickEmpty(Address weapon, const BoltCalls& calls) { Play(weapon, kEmptySound, calls); }

void SlideBolt(Address weapon, const BoltCalls& calls) {
    Play(weapon, kReadySound, calls);
    const auto model = Pointer(weapon + kModel);
    std::uint32_t mode = 0;
    std::int32_t variable = -1;
    std::uint8_t type = 0;
    if (!model || !ReadMemory(weapon + kMode, mode) || mode > 1 ||
        !ReadMemory(weapon + kVariables + (kSlideVariable + mode) * sizeof variable, variable) || variable < 0) return;
    const auto variables = Pointer(model - 0x20 + kModelVariables);
    if (!variables || !ReadMemory(variables + variable * kVariableSize + kVariableType, type) || type < 1 || type > 2) return;
    const float value = static_cast<float>(kSlideValue + mode);
    calls.pulse(reinterpret_cast<void*>(model - 0x20), variable, &value, 1e-5f);
}

}  // namespace decima
