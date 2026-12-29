#include "decima/components.h"

#include <array>
#include <optional>

#include "decima/memory.h"

namespace decima {
namespace {

using Address = std::uintptr_t;

template <class T>
std::optional<T> Read(Address at) noexcept {
    T value{};
    return ReadMemory(at, value) ? std::optional{value} : std::nullopt;
}

Address Ptr(Address at) noexcept { return Read<Address>(at).value_or(0); }

}  // namespace

// The native lookup at 0x11FFA0 searches component type keys in a sorted vector.
Address MappedComponent(Address entity, Address key) noexcept {
    const auto type = Read<std::array<std::uint16_t, 2>>(key);
    if (!type || (*type)[0] == UINT16_MAX) return 0;
    const auto map = entity + 0xA0;
    const auto count = Read<std::int32_t>(map + 0x10).value_or(0);
    const auto descriptors = Ptr(map + 0x18), components = Ptr(map + 8);
    if (count <= 0 || count > 128 || !descriptors || !components) return 0;
    int lo = 0, hi = count;
    while (lo < hi) {
        const int mid = lo + (hi - lo) / 2;
        const auto candidate = Read<std::uint16_t>(descriptors + mid * 2);
        if (!candidate) return 0;
        if (*candidate < (*type)[0]) lo = mid + 1;
        else hi = mid;
    }
    if (lo == count) return 0;
    const auto found = Read<std::uint16_t>(descriptors + lo * 2);
    if (!found || *found < (*type)[0] || (*found - (*type)[0]) > (*type)[1]) return 0;
    return Ptr(components + lo * sizeof(Address));
}

}  // namespace decima
