#include "decima/muzzle.h"

#include "decima/memory.h"

namespace decima {

std::optional<BodyFrame> ReadMuzzle(const void* behaviour, const void* output, Gun expected) noexcept {
    constexpr std::size_t kOwner = 0x50, kModel = 0x2188, kBehaviour = 0x21C0;
    const auto source = reinterpret_cast<std::uintptr_t>(behaviour);
    if (!output || !source || !expected.weapon || !expected.id || source > UINTPTR_MAX - kOwner ||
        expected.weapon > UINTPTR_MAX - kBehaviour) return {};
    std::uintptr_t owner{}, back{};
    std::uint16_t model{};
    if (!ReadMemory(source + kOwner, owner) || owner != expected.weapon ||
        !ReadMemory(owner + kBehaviour, back) || back != source ||
        !ReadMemory(owner + kModel, model) || model != expected.id) return {};
    return ReadWorldFrame(reinterpret_cast<std::uintptr_t>(output));
}

}  // namespace decima
